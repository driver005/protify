module;

#include <cerrno>
#include <linux/time_types.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/uio.h>
#include <unistd.h>

export module io_base_leverage:posix;

import std;
import :types;
import :uring;

export namespace io::base::leverage {


// Pending operation structure
class PendingOp
{
public:
    void set_callback(completion_callback callback)
    {
        m_callback = std::move(callback);
    }

    void set_buffer(void* buffer)
    {
        m_buffer = buffer;
    }

    void set_buffer_size(unsigned buffer_size)
    {
        m_buffer_size = buffer_size;
    }

    void set_offset(off_t offset)
    {
        m_offset = offset;
    }

    void set_op_type(int op_type)
    {
        m_op_type = op_type;
    }

    [[nodiscard]] completion_callback& get_callback()
    {
        return m_callback;
    }

    [[nodiscard]] void* get_buffer() const
    {
        return m_buffer;
    }

    [[nodiscard]] unsigned get_buffer_size() const
    {
        return m_buffer_size;
    }

    [[nodiscard]] off_t get_offset() const
    {
        return m_offset;
    }

    [[nodiscard]] int get_op_type() const
    {
        return m_op_type;
    }

private:
    completion_callback m_callback;
    void* m_buffer = nullptr;
    unsigned m_buffer_size = 0;
    off_t m_offset = 0;
    int m_op_type = 0;
};

class Context
{
public:
    /**
     * @brief Builds the ring immediately; there is no lazy init.
     * @param entries submission queue depth to reserve.
     * @param flags io_uring setup flags (e.g. `liburing::SETUP_SQPOLL`).
     * @param wq_fd worker-queue fd to attach to, or 0 for a fresh one.
     * @throws std::system_error via `panic_on_err()` if init fails.
     */
    Context(int entries = 64, std::uint32_t flags = 0, std::uint32_t wq_fd = 0) :
        m_ring{}
    {
        // m_probe_ops{}
        init(entries, flags, wq_fd);
    };

    /**
     * @brief Tears the ring down once via `cleanup()`; idempotent.
     */
    ~Context() noexcept
    {
        cleanup();
    }

    // Non-copyable, non-movable
    /** @brief Deleted: copying an owning `io_uring` ring would double-own kernel resources. */
    Context(const Context&) = delete;
    /** @brief Deleted: same reasoning as the copy ctor. */
    Context& operator=(const Context&) = delete;
    /** @brief Deleted: the ring's address is baked into in-flight SQEs. */
    Context(Context&&) = delete;
    /** @brief Deleted, mirroring the move ctor. */
    Context& operator=(Context&&) = delete;

    /**
     * @brief Stands up the ring via `io_uring_queue_init_params`; an SQPOLL retry drops it.
     * @note Called from the ctor; only call it yourself if you know why.
     * @param entries submission queue depth to reserve.
     * @param flags io_uring setup flags.
     * @param wq_fd worker-queue fd to attach to, or 0 for a fresh one.
     * @throws std::system_error via `panic_on_err()` if the init call fails.
     */
    void init(int entries, std::uint32_t flags, std::uint32_t wq_fd)
    {
        // build the params struct the kernel wants — sq/cq_entries stay 0 so the kernel picks
        // its own sizing off of `entries`
        liburing::io_uring_params params = {
            .sq_entries = 0,
            .cq_entries = 0,
            .flags = flags,
            .sq_thread_cpu = 0,
            .sq_thread_idle = 0,
            .features = 0,
            .wq_fd = wq_fd,
            .resv = {},
            .sq_off = {},
            .cq_off = {},
        };

        // stand up the ring for real — any failure here is fatal, panic_on_err throws
        int ret = liburing::io_uring_queue_init_params(entries, &m_ring, &params);
        if (ret < 0 && (flags & liburing::SETUP_SQPOLL) != 0) {
            // SQPOLL is privileged on many kernels; retry as an ordinary ring.
            params.flags &= ~static_cast<std::uint32_t>(liburing::SETUP_SQPOLL);
            ret = liburing::io_uring_queue_init_params(entries, &m_ring, &params);
        }
        if (ret < 0) {
            panic_on_err("queue_init_params", ret, false);
        }
        m_initialized = true;

        verbose_print("Linux io_uring initialized");
    };

    /** @brief Tears down the ring via `io_uring_queue_exit`; repeat calls are no-ops. */
    void cleanup() noexcept
    {
        if (m_initialized) {
            liburing::io_uring_queue_exit(&m_ring);
            m_initialized = false;
        }
    };

    /**
     * @brief Hands out a fresh SQE, flushing and resubmitting when the SQ is full.
     * @note Every async op goes through here before its `io_uring_prep_*` call.
     * @return a ready-to-fill SQE; never null, it panics instead.
     * @throws std::system_error via `panic()` on `ENOMEM` even after a retry.
     */
    liburing::io_uring_sqe* get_sqe_safe()
    {
        // fast path, bet — SQ isn't full, hand back the SQE straight away
        auto* sqe = liburing::io_uring_get_sqe(&m_ring);
        if (sqe != nullptr) {
            ++m_pending_ops;
            return sqe;
        }

        // SQ is full: process completions first so their callbacks run and the ring can
        // accept more submissions, then retry.
        process_completions();
        liburing::io_uring_submit(&m_ring);

        sqe = liburing::io_uring_get_sqe(&m_ring);
        if (sqe != nullptr) {
            ++m_pending_ops;
            return sqe;
        }
        panic("liburing::io_uring_get_sqe", liburing::enomem);
    };

    /**
     * @brief Stamps SQE flags and hangs a heap `PendingOp` off the SQE's `user_data`.
     * @warning `release()` hands ownership to the SQE; an op that never completes leaks.
     * @param sqe the SQE to finish; its `io_uring_prep_*` call must already be filled in.
     * @param callback completion callback for the matching CQE.
     * @param iflags io_uring SQE flags (e.g. `IOSQE_IO_LINK`).
     */
    static void
    submit_async(liburing::io_uring_sqe* sqe, completion_callback callback, std::uint8_t iflags)
    {
        // stamp the requested SQE flags onto the already-prepped entry
        liburing::io_uring_sqe_set_flags(sqe, iflags);

        // wrap the callback in a heap PendingOp and hang it off the SQE's user_data — release()
        // hands ownership to the kernel, process_completions() reclaims it later
        auto op = std::make_unique<PendingOp>();
        op->set_callback(std::move(callback));
        liburing::io_uring_sqe_set_data(sqe, op.release());
    };

    /**
     * @brief Drains ready CQEs, reclaims each `PendingOp`, and fires its callback with the result.
     */
    void process_completions()
    {
        // walk every ready cqe, reclaim its PendingOp, and fire the stashed callback with the
        // syscall result — this is the other half of submit_async()'s handoff
        liburing::for_each_cqe(
            &m_ring,
            [&](auto cqe)
            {
                ++m_cqe_count;
                if (m_pending_ops > 0) {
                    --m_pending_ops;
                }

                // a null op means this cqe wasn't tagged with user_data — no cap, nothing to
                // reclaim/call
                auto* op = static_cast<PendingOp*>(liburing::io_uring_cqe_get_data(cqe));
                if (op) {
                    int result = cqe->res;
                    auto callback = std::move(op->get_callback());
                    delete op; // NOLINT(cppcoreguidelines-owning-memory) — would need gsl::owner<>
                               // annotation; no GSL dependency in this codebase

                    if (callback) {
                        callback(result);
                    }
                }
            }
        );

        verbose_print("{}: Found {} cqe(s), looping...\n", __FILE__, m_cqe_count);

        // tell the kernel we're done with everything we just walked, then reset the counter
        liburing::io_uring_cq_advance(&m_ring, m_cqe_count);
        m_cqe_count = 0;
    };

    /**
     * @brief Overwrites the pending-CQE counter directly.
     * @param count the new count; here for tests, normal flow manages it internally.
     */
    void set_cqe_count(unsigned count)
    {
        m_cqe_count = count;
    }

    /**
     * @brief The raw ring pointer, for `liburing::io_uring_prep_*` calls.
     * @return a mutable pointer to `m_ring`.
     */
    [[nodiscard]] liburing::io_uring* get_ring() noexcept
    {
        return &m_ring;
    }

    /**
     * @brief Const `get_ring()` overload.
     * @return a const pointer to `m_ring`.
     */
    [[nodiscard]] const liburing::io_uring* get_ring() const noexcept
    {
        return &m_ring;
    }

    [[nodiscard]] unsigned pending_ops() const noexcept
    {
        return m_pending_ops;
    }


private:
    liburing::io_uring m_ring;
    bool m_initialized{false};
    unsigned m_cqe_count = 0;
    unsigned m_pending_ops = 0;
    // std::array<bool, 128> m_probe_ops;
};

/**
 * @brief io_uring ctor: builds a live `Context{entries, flags, wq_fd}`.
 */
template<>
Leverager<Context>::Leverager(int entries, std::uint32_t flags, std::uint32_t wq_fd) :
    m_context{Context{entries, flags, wq_fd}} {};

/**
 * @brief io_uring dtor: defaulted, so `m_context`'s own dtor runs `cleanup()` once.
 */
template<>
Leverager<Context>::~Leverager() noexcept = default;

/**
 * @brief io_uring `run()`: submits what's queued, blocks for one completion, then drains.
 */
template<>
void Leverager<Context>::run()
{
    if (m_context.pending_ops() == 0 && liburing::io_uring_cq_ready(m_context.get_ring()) == 0) {
        return;
    }
    int ret = liburing::io_uring_submit_and_wait(m_context.get_ring(), 1);
    if (ret == -EINTR) {
        ret = liburing::io_uring_submit_and_wait(m_context.get_ring(), 1);
    }
    if (ret >= 0) {
        m_context.process_completions();
    }
}

/**
 * @brief io_uring `readv()`: preps via `io_uring_prep_readv`; params on the primary decl.
 */
template<>
void Leverager<Context>::readv(
    int file_descriptor,
    const iovec* iovecs,
    unsigned nr_vecs,
    off_t offset,
    completion_callback callback,
    std::uint8_t iflags
)
{
    auto* sqe = m_context.get_sqe_safe();
    liburing::io_uring_prep_readv(sqe, file_descriptor, iovecs, nr_vecs, offset);
    Context::submit_async(sqe, std::move(callback), iflags);
}

/**
 * @brief io_uring `readv2()`: preps via `io_uring_prep_readv2`; params on the primary decl.
 */
template<>
void Leverager<Context>::readv2(
    int file_descriptor,
    const iovec* iovecs,
    unsigned nr_vecs,
    off_t offset,
    int flags,
    completion_callback callback,
    std::uint8_t iflags
)
{
    auto* sqe = m_context.get_sqe_safe();
    liburing::io_uring_prep_readv2(sqe, file_descriptor, iovecs, nr_vecs, offset, flags);
    Context::submit_async(sqe, std::move(callback), iflags);
}

/**
 * @brief io_uring `writev()`: preps via `io_uring_prep_writev`; params on the primary decl.
 */
template<>
void Leverager<Context>::writev(
    int file_descriptor,
    const iovec* iovecs,
    unsigned nr_vecs,
    off_t offset,
    completion_callback callback,
    std::uint8_t iflags
)
{
    auto* sqe = m_context.get_sqe_safe();
    liburing::io_uring_prep_writev(sqe, file_descriptor, iovecs, nr_vecs, offset);
    Context::submit_async(sqe, std::move(callback), iflags);
}

/**
 * @brief io_uring `writev2()`: preps via `io_uring_prep_writev2`; params on the primary decl.
 */
template<>
void Leverager<Context>::writev2(
    int file_descriptor,
    const iovec* iovecs,
    unsigned nr_vecs,
    off_t offset,
    int flags,
    completion_callback callback,
    std::uint8_t iflags
)
{
    auto* sqe = m_context.get_sqe_safe();
    liburing::io_uring_prep_writev2(sqe, file_descriptor, iovecs, nr_vecs, offset, flags);
    Context::submit_async(sqe, std::move(callback), iflags);
}

/**
 * @brief io_uring `read()`: preps via `io_uring_prep_read`; params on the primary decl.
 */
template<>
void Leverager<Context>::read(
    int file_descriptor,
    void* buf,
    unsigned nbytes,
    off_t offset,
    completion_callback callback,
    std::uint8_t iflags
)
{
    auto* sqe = m_context.get_sqe_safe();
    liburing::io_uring_prep_read(sqe, file_descriptor, buf, nbytes, offset);
    Context::submit_async(sqe, std::move(callback), iflags);
}

/**
 * @brief io_uring `write()`: preps via `io_uring_prep_write`; params on the primary decl.
 */
template<>
void Leverager<Context>::write(
    int file_descriptor,
    const void* buf,
    unsigned nbytes,
    off_t offset,
    completion_callback callback,
    std::uint8_t iflags
)
{
    auto* sqe = m_context.get_sqe_safe();
    liburing::io_uring_prep_write(sqe, file_descriptor, buf, nbytes, offset);
    Context::submit_async(sqe, std::move(callback), iflags);
}

/**
 * @brief io_uring `read_fixed()`: preps via `io_uring_prep_read_fixed`; buffer must be registered.
 */
template<>
void Leverager<Context>::read_fixed(
    int file_descriptor,
    void* buf,
    unsigned nbytes,
    off_t offset,
    int buf_index,
    completion_callback callback,
    std::uint8_t iflags
)
{
    auto* sqe = m_context.get_sqe_safe();
    liburing::io_uring_prep_read_fixed(sqe, file_descriptor, buf, nbytes, offset, buf_index);
    Context::submit_async(sqe, std::move(callback), iflags);
}

/**
 * @brief io_uring `write_fixed()`: preps via `io_uring_prep_write_fixed`; params on the decl.
 */
template<>
void Leverager<Context>::write_fixed(
    int file_descriptor,
    const void* buf,
    unsigned nbytes,
    off_t offset,
    int buf_index,
    completion_callback callback,
    std::uint8_t iflags
)
{
    auto* sqe = m_context.get_sqe_safe();
    liburing::io_uring_prep_write_fixed(sqe, file_descriptor, buf, nbytes, offset, buf_index);
    Context::submit_async(sqe, std::move(callback), iflags);
}

/**
 * @brief io_uring `fsync()`: preps via `io_uring_prep_fsync`; params on the primary decl.
 */
template<>
void Leverager<Context>::fsync(
    int file_descriptor,
    unsigned fsync_flags,
    completion_callback callback,
    std::uint8_t iflags
)
{
    auto* sqe = m_context.get_sqe_safe();
    liburing::io_uring_prep_fsync(sqe, file_descriptor, fsync_flags);
    Context::submit_async(sqe, std::move(callback), iflags);
}

/**
 * @brief io_uring `sync_file_range()`: generic `io_uring_prep_rw` plus a patched flags field.
 * @note No dedicated prep helper here, so `sync_range_flags` goes onto the SQE directly.
 */
template<>
void Leverager<Context>::sync_file_range(
    int file_descriptor,
    off64_t offset,
    off64_t nbytes,
    unsigned sync_range_flags,
    completion_callback callback,
    std::uint8_t iflags
)
{
    auto* sqe = m_context.get_sqe_safe();
    liburing::io_uring_prep_rw(
        liburing::OP_SYNC_FILE_RANGE,
        sqe,
        file_descriptor,
        nullptr,
        nbytes,
        offset
    );
    sqe->sync_range_flags =
        sync_range_flags; // NOLINT(cppcoreguidelines-pro-type-union-access) — sqe is a
                          // kernel io_uring_sqe C struct with a union layout; no encapsulation
                          // possible without wrapping the liburing ABI type
    Context::submit_async(sqe, std::move(callback), iflags);
}

/**
 * @brief io_uring `recvmsg()`: preps via `io_uring_prep_recvmsg`; params on the primary decl.
 */
template<>
void Leverager<Context>::recvmsg(
    int sockfd,
    msghdr* msg,
    std::uint32_t flags,
    completion_callback callback,
    std::uint8_t iflags
)
{
    auto* sqe = m_context.get_sqe_safe();
    liburing::io_uring_prep_recvmsg(sqe, sockfd, msg, flags);
    Context::submit_async(sqe, std::move(callback), iflags);
}

/**
 * @brief io_uring `sendmsg()`: preps via `io_uring_prep_sendmsg`; params on the primary decl.
 */
template<>
void Leverager<Context>::sendmsg(
    int sockfd,
    const msghdr* msg,
    std::uint32_t flags,
    completion_callback callback,
    std::uint8_t iflags
)
{
    auto* sqe = m_context.get_sqe_safe();
    liburing::io_uring_prep_sendmsg(sqe, sockfd, msg, flags);
    Context::submit_async(sqe, std::move(callback), iflags);
}

/**
 * @brief io_uring `recv()`: preps via `io_uring_prep_recv`; params on the primary decl.
 */
template<>
void Leverager<Context>::recv(
    int sockfd,
    void* buf,
    unsigned nbytes,
    std::uint32_t flags,
    completion_callback callback,
    std::uint8_t iflags
)
{
    auto* sqe = m_context.get_sqe_safe();
    liburing::io_uring_prep_recv(sqe, sockfd, buf, nbytes, static_cast<int>(flags));
    Context::submit_async(sqe, std::move(callback), iflags);
}

/**
 * @brief io_uring `send()`: preps via `io_uring_prep_send`; params on the primary decl.
 */
template<>
void Leverager<Context>::send(
    int sockfd,
    const void* buf,
    unsigned nbytes,
    std::uint32_t flags,
    completion_callback callback,
    std::uint8_t iflags
)
{
    auto* sqe = m_context.get_sqe_safe();
    liburing::io_uring_prep_send(sqe, sockfd, buf, nbytes, static_cast<int>(flags));
    Context::submit_async(sqe, std::move(callback), iflags);
}

/**
 * @brief io_uring readiness `poll()`: real `io_uring_prep_poll_add` watch, unlike win32's stub.
 */
template<>
void Leverager<Context>::poll(
    int file_descriptor,
    short poll_mask,
    completion_callback callback,
    std::uint8_t iflags
)
{
    auto* sqe = m_context.get_sqe_safe();
    liburing::io_uring_prep_poll_add(sqe, file_descriptor, poll_mask);
    Context::submit_async(sqe, std::move(callback), iflags);
}

/**
 * @brief io_uring `yield()`: preps via `io_uring_prep_nop`; params on the primary decl.
 */
template<>
void Leverager<Context>::yield(completion_callback callback, std::uint8_t iflags)
{
    auto* sqe = m_context.get_sqe_safe();
    liburing::io_uring_prep_nop(sqe);
    Context::submit_async(sqe, std::move(callback), iflags);
}

/**
 * @brief io_uring `accept()`: preps via `io_uring_prep_accept`; params on the primary decl.
 */
template<>
void Leverager<Context>::accept(
    int file_descriptor,
    sockaddr* addr,
    socklen_t* addrlen,
    int flags,
    completion_callback callback,
    std::uint8_t iflags
)
{
    auto* sqe = m_context.get_sqe_safe();
    liburing::io_uring_prep_accept(sqe, file_descriptor, addr, addrlen, flags);
    Context::submit_async(sqe, std::move(callback), iflags);
}

/**
 * @brief io_uring `connect()`: preps via `io_uring_prep_connect`; params on the primary decl.
 */
template<>
void Leverager<Context>::connect(
    int file_descriptor,
    sockaddr* addr,
    socklen_t addrlen,
    completion_callback callback,
    std::uint8_t iflags
)
{
    auto* sqe = m_context.get_sqe_safe();
    liburing::io_uring_prep_connect(sqe, file_descriptor, addr, addrlen);
    Context::submit_async(sqe, std::move(callback), iflags);
}

/**
 * @brief io_uring `timeout()`: preps via `io_uring_prep_timeout`, count and flags fixed at 0.
 */
template<>
void Leverager<Context>::timeout(
    __kernel_timespec* timeout_spec,
    completion_callback callback,
    std::uint8_t iflags
)
{
    auto* sqe = m_context.get_sqe_safe();
    liburing::io_uring_prep_timeout(sqe, timeout_spec, 0, 0);
    Context::submit_async(sqe, std::move(callback), iflags);
}

/**
 * @brief io_uring `openat()`: preps via `io_uring_prep_openat`; params on the primary decl.
 */
template<>
void Leverager<Context>::openat(
    int dfd,
    const char* path,
    int flags,
    mode_t mode,
    completion_callback callback,
    std::uint8_t iflags
)
{
    auto* sqe = m_context.get_sqe_safe();
    liburing::io_uring_prep_openat(sqe, dfd, path, flags, mode);
    Context::submit_async(sqe, std::move(callback), iflags);
}

/**
 * @brief io_uring `close()`: preps via `io_uring_prep_close`; params on the primary decl.
 */
template<>
void Leverager<Context>::close(
    int file_descriptor,
    completion_callback callback,
    std::uint8_t iflags
)
{
    auto* sqe = m_context.get_sqe_safe();
    liburing::io_uring_prep_close(sqe, file_descriptor);
    Context::submit_async(sqe, std::move(callback), iflags);
}

/**
 * @brief io_uring `statx()`: preps via `io_uring_prep_statx`; params on the primary decl.
 */
template<>
void Leverager<Context>::statx(
    int dfd,
    const char* path,
    int flags,
    unsigned mask,
    struct statx* statxbuf,
    completion_callback callback,
    std::uint8_t iflags
)
{
    auto* sqe = m_context.get_sqe_safe();
    liburing::io_uring_prep_statx(sqe, dfd, path, flags, mask, statxbuf);
    Context::submit_async(sqe, std::move(callback), iflags);
}

/**
 * @brief io_uring `splice()`: preps via `io_uring_prep_splice`; params on the primary decl.
 */
template<>
void Leverager<Context>::splice(
    int fd_in,
    off_t off_in,
    int fd_out,
    off_t off_out,
    std::size_t nbytes,
    unsigned flags,
    completion_callback callback,
    std::uint8_t iflags
)
{
    auto* sqe = m_context.get_sqe_safe();
    liburing::io_uring_prep_splice(sqe, fd_in, off_in, fd_out, off_out, nbytes, flags);
    Context::submit_async(sqe, std::move(callback), iflags);
}

/**
 * @brief io_uring `tee()`: preps via `io_uring_prep_tee`; params on the primary decl.
 */
template<>
void Leverager<Context>::tee(
    int fd_in,
    int fd_out,
    std::size_t nbytes,
    unsigned flags,
    completion_callback callback,
    std::uint8_t iflags
)
{
    auto* sqe = m_context.get_sqe_safe();
    liburing::io_uring_prep_tee(sqe, fd_in, fd_out, nbytes, flags);
    Context::submit_async(sqe, std::move(callback), iflags);
}

/**
 * @brief io_uring `shutdown()`: preps via `io_uring_prep_shutdown`; params on the primary decl.
 */
template<>
void Leverager<Context>::shutdown(
    int file_descriptor,
    int how,
    completion_callback callback,
    std::uint8_t iflags
)
{
    auto* sqe = m_context.get_sqe_safe();
    liburing::io_uring_prep_shutdown(sqe, file_descriptor, how);
    Context::submit_async(sqe, std::move(callback), iflags);
}

/**
 * @brief io_uring `renameat()`: preps via `io_uring_prep_renameat`; params on the primary decl.
 */
template<>
void Leverager<Context>::renameat(
    int olddfd,
    const char* oldpath,
    int newdfd,
    const char* newpath,
    unsigned flags,
    completion_callback callback,
    std::uint8_t iflags
)
{
    auto* sqe = m_context.get_sqe_safe();
    liburing::io_uring_prep_renameat(sqe, olddfd, oldpath, newdfd, newpath, flags);
    Context::submit_async(sqe, std::move(callback), iflags);
}

/**
 * @brief io_uring `mkdirat()`: preps via `io_uring_prep_mkdirat`; params on the primary decl.
 */
template<>
void Leverager<Context>::mkdirat(
    int dirfd,
    const char* pathname,
    mode_t mode,
    completion_callback callback,
    std::uint8_t iflags
)
{
    auto* sqe = m_context.get_sqe_safe();
    liburing::io_uring_prep_mkdirat(sqe, dirfd, pathname, mode);
    Context::submit_async(sqe, std::move(callback), iflags);
}

/**
 * @brief io_uring `symlinkat()`: preps via `io_uring_prep_symlinkat`; params on the decl.
 */
template<>
void Leverager<Context>::symlinkat(
    const char* target,
    int newdirfd,
    const char* linkpath,
    completion_callback callback,
    std::uint8_t iflags
)
{
    auto* sqe = m_context.get_sqe_safe();
    liburing::io_uring_prep_symlinkat(sqe, target, newdirfd, linkpath);
    Context::submit_async(sqe, std::move(callback), iflags);
}

/**
 * @brief io_uring `linkat()`: preps via `io_uring_prep_linkat`; params on the primary decl.
 */
template<>
void Leverager<Context>::linkat(
    int olddirfd,
    const char* oldpath,
    int newdirfd,
    const char* newpath,
    int flags,
    completion_callback callback,
    std::uint8_t iflags
)
{
    auto* sqe = m_context.get_sqe_safe();
    liburing::io_uring_prep_linkat(sqe, olddirfd, oldpath, newdirfd, newpath, flags);
    Context::submit_async(sqe, std::move(callback), iflags);
}

/**
 * @brief io_uring `unlinkat()`: preps via `io_uring_prep_unlinkat`; params on the primary decl.
 */
template<>
void Leverager<Context>::unlinkat(
    int dfd,
    const char* path,
    unsigned flags,
    completion_callback callback,
    std::uint8_t iflags
)
{
    auto* sqe = m_context.get_sqe_safe();
    liburing::io_uring_prep_unlinkat(sqe, dfd, path, static_cast<int>(flags));
    Context::submit_async(sqe, std::move(callback), iflags);
}

/**
 * @brief io_uring `msg_ring()`: preps via `io_uring_prep_msg_ring`; params on the primary decl.
 */
template<>
void Leverager<Context>::msg_ring(
    int file_descriptor,
    unsigned len,
    std::uint64_t data,
    unsigned flags,
    completion_callback callback,
    std::uint8_t iflags
)
{
    auto* sqe = m_context.get_sqe_safe();
    liburing::io_uring_prep_msg_ring(sqe, file_descriptor, len, data, flags);
    Context::submit_async(sqe, std::move(callback), iflags);
}

/**
 * @brief io_uring non-blocking `poll()`: peeks one CQE and drains only if one is ready.
 */
template<>
void Leverager<Context>::poll()
{
    // non-blocking peek — only drain the completion queue if something's actually ready
    liburing::io_uring_cqe* cqe = nullptr;
    if (liburing::io_uring_peek_cqe(m_context.get_ring(), &cqe) == 0) {
        m_context.process_completions();
    }
}

/**
 * @brief io_uring `stop()`: flips `m_running` false; a blocked submit-and-wait will notice.
 */
template<>
void Leverager<Context>::stop()
{
    m_running = false;
}

/**
 * @brief io_uring `register_files()`: wraps `io_uring_register_files`.
 * @throws std::system_error via `panic_on_err()` if registration fails.
 */
template<>
void Leverager<Context>::register_files(std::span<const int> fds)
{
    int ret = liburing::io_uring_register_files(
        m_context.get_ring(),
        fds.data(),
        static_cast<unsigned>(fds.size())
    );
    panic_on_err("liburing::io_uring_register_files", ret, false);
}

/**
 * @brief io_uring `register_files_update()`: wraps `io_uring_register_files_update`.
 * @throws std::system_error via `panic_on_err()` if the update fails.
 */
template<>
void Leverager<Context>::register_files_update(unsigned off, std::span<int> files)
{
    int ret = liburing::io_uring_register_files_update(
        m_context.get_ring(),
        off,
        files.data(),
        static_cast<unsigned>(files.size())
    );
    panic_on_err("liburing::io_uring_register_files_update", ret, false);
}

/**
 * @brief io_uring `unregister_files()`: wraps `io_uring_unregister_files`.
 * @return the raw syscall result.
 */
template<>
int Leverager<Context>::unregister_files() noexcept
{
    return liburing::io_uring_unregister_files(m_context.get_ring());
}

/**
 * @brief io_uring `register_buffers()`: wraps `io_uring_register_buffers`.
 * @throws std::system_error via `panic_on_err()` if registration fails.
 */
template<>
void Leverager<Context>::register_buffers(std::span<const iovec> iovecs)
{
    int ret = liburing::io_uring_register_buffers(
        m_context.get_ring(),
        iovecs.data(),
        static_cast<unsigned>(iovecs.size())
    );
    panic_on_err("liburing::io_uring_register_buffers", ret, false);
}

/**
 * @brief io_uring `unregister_buffers()`: wraps `io_uring_unregister_buffers`.
 * @return the raw syscall result.
 */
template<>
int Leverager<Context>::unregister_buffers() noexcept
{
    return liburing::io_uring_unregister_buffers(m_context.get_ring());
}

/**
 * @brief io_uring `register_file()`: forwards to `register_files()` with a one-element span.
 */
template<>
void Leverager<Context>::register_file(int file_descriptor)
{
    register_files({&file_descriptor, 1});
}

/**
 * @brief io_uring `unregister_file()`: forwards to `register_files_update()` with a `-1` sentinel.
 * @warning `noexcept` here, yet the update path can throw; fixing it needs a cross-backend audit.
 */
// FIXME(clang-tidy): bugprone-exception-escape — register_files_update() calls panic_on_err(),
// which throws std::system_error on syscall failure; this function is declared noexcept in the
// primary template (types.cppm:693), so an explicit specialization here can't drop noexcept
// without also changing that shared declaration, which every backend (posix/uring/win32)
// specializes against. Needs a cross-backend audit, not a local guess.
template<>
void Leverager<Context>::unregister_file(unsigned int file_descriptor) noexcept
{
    int sentinel = -1;
    register_files_update(file_descriptor, {&sentinel, 1});
}

} // namespace io::base::leverage

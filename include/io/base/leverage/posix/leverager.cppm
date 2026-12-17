module;

#include <cerrno>
#include <linux/time_types.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/uio.h>
#include <unistd.h>

export module io_base_leverage:posix_leverager;

import std;
import :types;
import :uring;
import :panic;
import :posix_context;

export namespace io::base::leverage {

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
    m_context.submit_async(sqe, std::move(callback), iflags);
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
    m_context.submit_async(sqe, std::move(callback), iflags);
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
    m_context.submit_async(sqe, std::move(callback), iflags);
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
    m_context.submit_async(sqe, std::move(callback), iflags);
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
    m_context.submit_async(sqe, std::move(callback), iflags);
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
    m_context.submit_async(sqe, std::move(callback), iflags);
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
    m_context.submit_async(sqe, std::move(callback), iflags);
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
    m_context.submit_async(sqe, std::move(callback), iflags);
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
    m_context.submit_async(sqe, std::move(callback), iflags);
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
    m_context.submit_async(sqe, std::move(callback), iflags);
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
    m_context.submit_async(sqe, std::move(callback), iflags);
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
    m_context.submit_async(sqe, std::move(callback), iflags);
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
    m_context.submit_async(sqe, std::move(callback), iflags);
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
    m_context.submit_async(sqe, std::move(callback), iflags);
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
    m_context.submit_async(sqe, std::move(callback), iflags);
}

/**
 * @brief io_uring `yield()`: preps via `io_uring_prep_nop`; params on the primary decl.
 */
template<>
void Leverager<Context>::yield(completion_callback callback, std::uint8_t iflags)
{
    auto* sqe = m_context.get_sqe_safe();
    liburing::io_uring_prep_nop(sqe);
    m_context.submit_async(sqe, std::move(callback), iflags);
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
    m_context.submit_async(sqe, std::move(callback), iflags);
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
    m_context.submit_async(sqe, std::move(callback), iflags);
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
    m_context.submit_async(sqe, std::move(callback), iflags);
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
    m_context.submit_async(sqe, std::move(callback), iflags);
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
    m_context.submit_async(sqe, std::move(callback), iflags);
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
    m_context.submit_async(sqe, std::move(callback), iflags);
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
    m_context.submit_async(sqe, std::move(callback), iflags);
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
    m_context.submit_async(sqe, std::move(callback), iflags);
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
    m_context.submit_async(sqe, std::move(callback), iflags);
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
    m_context.submit_async(sqe, std::move(callback), iflags);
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
    m_context.submit_async(sqe, std::move(callback), iflags);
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
    m_context.submit_async(sqe, std::move(callback), iflags);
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
    m_context.submit_async(sqe, std::move(callback), iflags);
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
    m_context.submit_async(sqe, std::move(callback), iflags);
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
    m_context.submit_async(sqe, std::move(callback), iflags);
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
 * @throws std::system_error via `Panic{}.on_err()` if registration fails.
 */
template<>
void Leverager<Context>::register_files(std::span<const int> fds)
{
    int ret = liburing::io_uring_register_files(
        m_context.get_ring(),
        fds.data(),
        static_cast<unsigned>(fds.size())
    );
    Panic{}.on_err("liburing::io_uring_register_files", ret, false);
}

/**
 * @brief io_uring `register_files_update()`: wraps `io_uring_register_files_update`.
 * @throws std::system_error via `Panic{}.on_err()` if the update fails.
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
    Panic{}.on_err("liburing::io_uring_register_files_update", ret, false);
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
 * @throws std::system_error via `Panic{}.on_err()` if registration fails.
 */
template<>
void Leverager<Context>::register_buffers(std::span<const iovec> iovecs)
{
    int ret = liburing::io_uring_register_buffers(
        m_context.get_ring(),
        iovecs.data(),
        static_cast<unsigned>(iovecs.size())
    );
    Panic{}.on_err("liburing::io_uring_register_buffers", ret, false);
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
// FIXME(clang-tidy): bugprone-exception-escape — register_files_update() calls Panic{}.on_err(),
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

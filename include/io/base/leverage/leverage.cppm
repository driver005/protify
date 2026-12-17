module;

#ifdef _WIN32
    #ifndef WIN32_LEAN_AND_MEAN
        #define WIN32_LEAN_AND_MEAN
    #endif
    #include <winsock2.h>
    #include <ws2tcpip.h>
    #include <cerrno>
    #include <ctime>
    #include <mswsock.h>
    #include <windows.h>
#else
    #include <cerrno>
    #include <linux/time_types.h>
    #include <sys/socket.h>
    #include <sys/stat.h>
    #include <sys/uio.h>
    #include <unistd.h>
#endif

export module io_base_leverage:leverage;

import std;
import shared;
import :platform_types;

export namespace io::base::leverage {

template<typename SharedContext>
class Leverager : public shared::HandlerBase
{
public:
    /**
     * @brief Builds the async I/O context; each platform specialization lives elsewhere.
     * @note The primary template is declaration only: real bodies are `Context` specializations.
     * @param entries submission queue depth (io_uring only).
     * @param flags io_uring setup flags; ignored on win32.
     * @param wq_fd worker-queue descriptor to attach to (`IORING_SETUP_ATTACH_WQ`).
     */
    Leverager(int entries = 64, std::uint32_t flags = 0, std::uint32_t wq_fd = 0);

    /**
     * @brief Tears down `m_context`; the real ring/IOCP teardown is platform-specific.
     */
    ~Leverager() noexcept override;

    /** @brief Deleted: copying an owning ring/IOCP handle would double-close it. */
    Leverager(const Leverager&) = delete;
    /** @brief Deleted, same reasoning as the copy ctor: no aliasing the handle. */
    Leverager& operator=(const Leverager&) = delete;
    /** @brief Deleted: downstream code holds refs and pointers into this instance. */
    Leverager(Leverager&&) = delete;
    /** @brief Deleted, mirroring the move ctor: this thing stays put once constructed. */
    Leverager& operator=(Leverager&&) = delete;

    // Async operation methods
    /**
     * @brief Queues a scatter-gather read (`preadv`-style); `callback` fires on completion.
     * @param descriptor file/socket descriptor to read from.
     * @param iovecs scatter buffers; caller-owned until `callback` fires.
     * @param nr_vecs number of entries in `iovecs`.
     * @param offset file offset to read from.
     * @param callback completion callback with bytes read or `-errno`.
     * @param iflags io_uring SQE flags; ignored on win32.
     */
    void readv(
        int descriptor,
        const iovec* iovecs,
        unsigned nr_vecs,
        off_t offset,
        completion_callback callback,
        std::uint8_t iflags = 0
    );

    /**
     * @brief `readv()` with an extra `flags` word (`preadv2`-style, e.g. `RWF_NOWAIT`).
     * @param descriptor file/socket descriptor to read from.
     * @param iovecs scatter buffers; caller-owned until `callback` fires.
     * @param nr_vecs number of entries in `iovecs`.
     * @param offset file offset to read from.
     * @param flags `preadv2`-style read flags.
     * @param callback completion callback with the syscall result.
     * @param iflags io_uring SQE flags; ignored on win32.
     */
    void readv2(
        int descriptor,
        const iovec* iovecs,
        unsigned nr_vecs,
        off_t offset,
        int flags,
        completion_callback callback,
        std::uint8_t iflags = 0
    );

    /**
     * @brief Queues a scatter-gather write (`pwritev`-style); `callback` fires on completion.
     * @param descriptor file/socket descriptor to write to.
     * @param iovecs scatter buffers; caller-owned until `callback` fires.
     * @param nr_vecs number of entries in `iovecs`.
     * @param offset file offset to write at.
     * @param callback completion callback with bytes written or `-errno`.
     * @param iflags io_uring SQE flags; ignored on win32.
     */
    void writev(
        int descriptor,
        const iovec* iovecs,
        unsigned nr_vecs,
        off_t offset,
        completion_callback callback,
        std::uint8_t iflags = 0
    );

    /**
     * @brief `writev()` with an extra `flags` word (`pwritev2`-style).
     * @param descriptor file/socket descriptor to write to.
     * @param iovecs scatter buffers; caller-owned until `callback` fires.
     * @param nr_vecs number of entries in `iovecs`.
     * @param offset file offset to write at.
     * @param flags `pwritev2`-style write flags.
     * @param callback completion callback with the syscall result.
     * @param iflags io_uring SQE flags; ignored on win32.
     */
    void writev2(
        int descriptor,
        const iovec* iovecs,
        unsigned nr_vecs,
        off_t offset,
        int flags,
        completion_callback callback,
        std::uint8_t iflags = 0
    );

    /**
     * @brief Queues a single-buffer read; `callback` fires on completion.
     * @param descriptor file/socket descriptor to read from.
     * @param buf destination buffer; caller-owned until `callback` fires.
     * @param nbytes max bytes to read into `buf`.
     * @param offset file offset to read from.
     * @param callback completion callback with the syscall result.
     * @param iflags io_uring SQE flags; ignored on win32.
     */
    void read(
        int descriptor,
        void* buf,
        unsigned nbytes,
        off_t offset,
        completion_callback callback,
        std::uint8_t iflags = 0
    );

    /**
     * @brief Queues a single-buffer write; `callback` fires on completion.
     * @param descriptor file/socket descriptor to write to.
     * @param buf source buffer; caller-owned until `callback` fires.
     * @param nbytes bytes to write from `buf`.
     * @param offset file offset to write at.
     * @param callback completion callback with the syscall result.
     * @param iflags io_uring SQE flags; ignored on win32.
     */
    void write(
        int descriptor,
        const void* buf,
        unsigned nbytes,
        off_t offset,
        completion_callback callback,
        std::uint8_t iflags = 0
    );

    /**
     * @brief Queues a read against a pre-registered fixed buffer (posix); plain read on win32.
     * @warning On posix `buf` must lie inside a registered buffer or the kernel rejects the op.
     * @param descriptor file/socket descriptor to read from.
     * @param buf destination buffer.
     * @param nbytes max bytes to read into `buf`.
     * @param offset file offset to read from.
     * @param buf_index index of the registered buffer `buf` lives in.
     * @param callback completion callback with the syscall result.
     * @param iflags io_uring SQE flags; ignored on win32.
     */
    void read_fixed(
        int descriptor,
        void* buf,
        unsigned nbytes,
        off_t offset,
        int buf_index,
        completion_callback callback,
        std::uint8_t iflags = 0
    );

    /**
     * @brief Fixed-buffer counterpart to `write()`; same registration caveat as `read_fixed()`.
     * @param descriptor file/socket descriptor to write to.
     * @param buf source buffer, inside a registered buffer on posix.
     * @param nbytes bytes to write from `buf`.
     * @param offset file offset to write at.
     * @param buf_index index of the registered buffer `buf` lives in.
     * @param callback completion callback with the syscall result.
     * @param iflags io_uring SQE flags; ignored on win32.
     */
    void write_fixed(
        int descriptor,
        const void* buf,
        unsigned nbytes,
        off_t offset,
        int buf_index,
        completion_callback callback,
        std::uint8_t iflags = 0
    );

    /**
     * @brief Queues an `fsync`/`FlushFileBuffers`-style flush.
     * @param descriptor file descriptor to sync.
     * @param fsync_flags posix fsync flags (e.g. `FSYNC_DATASYNC`); ignored on win32.
     * @param callback completion callback with the syscall result.
     * @param iflags io_uring SQE flags; ignored on win32.
     */
    void fsync(
        int descriptor,
        unsigned fsync_flags,
        completion_callback callback,
        std::uint8_t iflags = 0
    );

    /**
     * @brief Queues a `sync_file_range`-style partial flush; win32 proxies it to a full fsync.
     * @param descriptor file descriptor to sync a range of.
     * @param offset byte offset the range starts at.
     * @param nbytes byte length of the range (0 means "to EOF").
     * @param sync_range_flags `sync_file_range`-style flags.
     * @param callback completion callback with the syscall result.
     * @param iflags io_uring SQE flags; ignored on win32.
     */
    void sync_file_range(
        int descriptor,
        off64_t offset,
        off64_t nbytes,
        unsigned sync_range_flags,
        completion_callback callback,
        std::uint8_t iflags = 0
    );

    /**
     * @brief Queues a `recvmsg`-style receive for scatter buffers plus ancillary data.
     * @param sockfd socket descriptor to receive on.
     * @param msg message header describing destinations; caller-owned until `callback` fires.
     * @param flags `recvmsg` flags.
     * @param callback completion callback with the syscall result.
     * @param iflags io_uring SQE flags; ignored on win32.
     */
    void recvmsg(
        int sockfd,
        msghdr* msg,
        std::uint32_t flags,
        completion_callback callback,
        std::uint8_t iflags = 0
    );

    /**
     * @brief Queues a `sendmsg`-style send for scatter buffers plus ancillary data.
     * @param sockfd socket descriptor to send on.
     * @param msg message header describing sources; caller-owned until `callback` fires.
     * @param flags `sendmsg` flags.
     * @param callback completion callback with the syscall result.
     * @param iflags io_uring SQE flags; ignored on win32.
     */
    void sendmsg(
        int sockfd,
        const msghdr* msg,
        std::uint32_t flags,
        completion_callback callback,
        std::uint8_t iflags = 0
    );

    /**
     * @brief Queues a single-buffer `recv`.
     * @param sockfd socket descriptor to receive on.
     * @param buf destination buffer; caller-owned until `callback` fires.
     * @param nbytes max bytes to receive into `buf`.
     * @param flags `recv` flags.
     * @param callback completion callback with the syscall result.
     * @param iflags io_uring SQE flags; ignored on win32.
     */
    void recv(
        int sockfd,
        void* buf,
        unsigned nbytes,
        std::uint32_t flags,
        completion_callback callback,
        std::uint8_t iflags = 0
    );

    /**
     * @brief Queues a single-buffer `send`.
     * @param sockfd socket descriptor to send on.
     * @param buf source buffer; caller-owned until `callback` fires.
     * @param nbytes bytes to send from `buf`.
     * @param flags `send` flags.
     * @param callback completion callback with the syscall result.
     * @param iflags io_uring SQE flags; ignored on win32.
     */
    void send(
        int sockfd,
        const void* buf,
        unsigned nbytes,
        std::uint32_t flags,
        completion_callback callback,
        std::uint8_t iflags = 0
    );

    /**
     * @brief Queues a `poll`-style readiness watch; fires on the event mask, moves no data.
     * @warning win32 has no poll primitive; it calls `callback(0)` at once, no parity.
     * @param descriptor file/socket descriptor to poll.
     * @param poll_mask event mask to wait for (e.g. `POLLIN`).
     * @param callback completion callback once the mask is satisfied (immediately on win32).
     * @param iflags io_uring SQE flags; ignored on win32.
     */
    void poll(
        int descriptor,
        short poll_mask,
        completion_callback callback,
        std::uint8_t iflags = 0
    );

    /**
     * @brief Queues a no-op SQE for a completion round-trip; the cheapest yield into the loop.
     * @param callback completion callback once the nop lands.
     * @param iflags io_uring SQE flags; ignored on win32.
     */
    void yield(completion_callback callback, std::uint8_t iflags = 0);

    /**
     * @brief Queues an async `accept` on a listening socket.
     * @param descriptor listening socket descriptor.
     * @param addr out-param for the peer address; caller-owned until `callback` fires.
     * @param addrlen in: size of `addr`'s storage; out: actual peer address length.
     * @param flags `accept4`-style flags (e.g. `SOCK_NONBLOCK`).
     * @param callback completion callback with the new socket descriptor or `-errno`.
     * @param iflags io_uring SQE flags; ignored on win32.
     */
    void accept(
        int descriptor,
        sockaddr* addr,
        socklen_t* addrlen,
        int flags,
        completion_callback callback,
        std::uint8_t iflags = 0
    );

    /**
     * @brief Queues an async `connect`.
     * @param descriptor socket descriptor to connect.
     * @param addr peer address; caller-owned until `callback` fires.
     * @param addrlen length of `addr`.
     * @param callback completion callback with the syscall result.
     * @param iflags io_uring SQE flags; ignored on win32.
     */
    void connect(
        int descriptor,
        sockaddr* addr,
        socklen_t addrlen,
        completion_callback callback,
        std::uint8_t iflags = 0
    );

    /**
     * @brief Queues a one-shot timer; `callback` fires once it expires.
     * @param timeout_spec timeout spec (absolute or relative, backend-dependent).
     * @param callback completion callback once the timer fires.
     * @param iflags io_uring SQE flags; ignored on win32.
     */
    void timeout(
        __kernel_timespec* timeout_spec,
        completion_callback callback,
        std::uint8_t iflags = 0
    );

    /**
     * @brief Queues an async `openat`.
     * @param dfd directory descriptor `path` is relative to (or `AT_FDCWD`).
     * @param path path to open; caller-owned until `callback` fires.
     * @param flags `open`-style flags (e.g. `O_RDWR | O_CREAT`).
     * @param mode file mode bits used when creating a new file.
     * @param callback completion callback with the new descriptor or `-errno`.
     * @param iflags io_uring SQE flags; ignored on win32.
     */
    void openat(
        int dfd,
        const char* path,
        int flags,
        mode_t mode,
        completion_callback callback,
        std::uint8_t iflags = 0
    );

    /**
     * @brief Queues an async `close`.
     * @param descriptor descriptor to close.
     * @param callback completion callback with the syscall result.
     * @param iflags io_uring SQE flags; ignored on win32.
     */
    void close(int descriptor, completion_callback callback, std::uint8_t iflags = 0);

    /**
     * @brief Queues an async `statx`.
     * @param dfd directory descriptor `path` is relative to (or `AT_FDCWD`).
     * @param path path to stat; caller-owned until `callback` fires.
     * @param flags `statx`-style flags (e.g. `AT_SYMLINK_NOFOLLOW`).
     * @param mask which stat fields to actually fill in.
     * @param statxbuf out-param for the result; caller-owned until `callback` fires.
     * @param callback completion callback with the syscall result.
     * @param iflags io_uring SQE flags; ignored on win32.
     */
    void statx(
        int dfd,
        const char* path,
        int flags,
        unsigned mask,
        struct statx* statxbuf,
        completion_callback callback,
        std::uint8_t iflags = 0
    );

    /**
     * @brief Queues an async `splice` between two fds (zero-copy pipe move).
     * @param fd_in source descriptor.
     * @param off_in source offset, or `-1` to use and advance the current position.
     * @param fd_out destination descriptor.
     * @param off_out destination offset, or `-1` to use and advance the current position.
     * @param nbytes max bytes to move.
     * @param flags `splice`-style flags (e.g. `SPLICE_F_MOVE`).
     * @param callback completion callback with the syscall result.
     * @param iflags io_uring SQE flags; ignored on win32.
     */
    void splice(
        int fd_in,
        loff_t off_in,
        int fd_out,
        loff_t off_out,
        size_t nbytes,
        unsigned flags,
        completion_callback callback,
        std::uint8_t iflags = 0
    );

    /**
     * @brief Queues an async `tee`: like `splice()` but doesn't drain the source pipe.
     * @param fd_in source descriptor (must be a pipe).
     * @param fd_out destination descriptor (must be a pipe).
     * @param nbytes max bytes to duplicate.
     * @param flags `tee`-style flags.
     * @param callback completion callback with the syscall result.
     * @param iflags io_uring SQE flags; ignored on win32.
     */
    void tee(
        int fd_in,
        int fd_out,
        size_t nbytes,
        unsigned flags,
        completion_callback callback,
        std::uint8_t iflags = 0
    );

    /**
     * @brief Queues an async socket `shutdown`.
     * @param descriptor socket descriptor to shut down.
     * @param how which directions to shut down (`SHUT_RD`/`SHUT_WR`/`SHUT_RDWR`).
     * @param callback completion callback with the syscall result.
     * @param iflags io_uring SQE flags; ignored on win32.
     */
    void shutdown(int descriptor, int how, completion_callback callback, std::uint8_t iflags = 0);

    /**
     * @brief Queues an async `renameat2`.
     * @param olddfd directory descriptor `oldpath` is relative to.
     * @param oldpath current path; caller-owned until `callback` fires.
     * @param newdfd directory descriptor `newpath` is relative to.
     * @param newpath destination path; caller-owned until `callback` fires.
     * @param flags `renameat2`-style flags (e.g. `RENAME_NOREPLACE`).
     * @param callback completion callback with the syscall result.
     * @param iflags io_uring SQE flags; ignored on win32.
     */
    void renameat(
        int olddfd,
        const char* oldpath,
        int newdfd,
        const char* newpath,
        unsigned flags,
        completion_callback callback,
        std::uint8_t iflags = 0
    );

    /**
     * @brief Queues an async `mkdirat`.
     * @param dirfd directory descriptor `pathname` is relative to.
     * @param pathname directory path to create; caller-owned until `callback` fires.
     * @param mode permission bits for the new directory.
     * @param callback completion callback with the syscall result.
     * @param iflags io_uring SQE flags; ignored on win32.
     */
    void mkdirat(
        int dirfd,
        const char* pathname,
        mode_t mode,
        completion_callback callback,
        std::uint8_t iflags = 0
    );

    /**
     * @brief Queues an async `symlinkat`.
     * @param target what the symlink points at; caller-owned until `callback` fires.
     * @param newdirfd directory descriptor `linkpath` is relative to.
     * @param linkpath where the new symlink gets created; caller-owned until `callback` fires.
     * @param callback completion callback with the syscall result.
     * @param iflags io_uring SQE flags; ignored on win32.
     */
    void symlinkat(
        const char* target,
        int newdirfd,
        const char* linkpath,
        completion_callback callback,
        std::uint8_t iflags = 0
    );

    /**
     * @brief Queues an async `linkat` (hard link).
     * @param olddirfd directory descriptor `oldpath` is relative to.
     * @param oldpath existing path to link from; caller-owned until `callback` fires.
     * @param newdirfd directory descriptor `newpath` is relative to.
     * @param newpath new hard link path; caller-owned until `callback` fires.
     * @param flags `linkat`-style flags (e.g. `AT_SYMLINK_FOLLOW`).
     * @param callback completion callback with the syscall result.
     * @param iflags io_uring SQE flags; ignored on win32.
     */
    void linkat(
        int olddirfd,
        const char* oldpath,
        int newdirfd,
        const char* newpath,
        int flags,
        completion_callback callback,
        std::uint8_t iflags = 0
    );

    /**
     * @brief Queues an async `unlinkat`.
     * @param dfd directory descriptor `path` is relative to.
     * @param path path to remove; caller-owned until `callback` fires.
     * @param flags `unlinkat`-style flags (e.g. `AT_REMOVEDIR` to rmdir instead).
     * @param callback completion callback with the syscall result.
     * @param iflags io_uring SQE flags; ignored on win32.
     */
    void unlinkat(
        int dfd,
        const char* path,
        unsigned flags,
        completion_callback callback,
        std::uint8_t iflags = 0
    );

    /**
     * @brief Queues an io_uring `msg_ring`, poking a message into another ring's CQ.
     * @warning Posix-only; the win32 backend just returns an error.
     * @param descriptor the target ring's descriptor to message.
     * @param len value threaded through as the target CQE's `res` field.
     * @param data value threaded through as the target CQE's `user_data`.
     * @param flags `msg_ring`-style flags.
     * @param callback completion callback with the result on the *sending* ring.
     * @param iflags io_uring SQE flags; ignored on win32.
     */
    void msg_ring(
        int descriptor,
        unsigned len,
        std::uint64_t data,
        unsigned flags,
        completion_callback callback,
        std::uint8_t iflags = 0
    );

    /**
     * @brief Submits queued ops, waits for at least one completion, then drains the CQ.
     * @note The core pump: call it in a loop or queued ops never progress.
     */
    void run();
    /**
     * @brief Non-blocking completion drain: handles whatever has already landed, never waits.
     */
    void poll();
    /** @brief Flags the run loop to stop; win32 also wakes the IOCP so a blocked run() notices.
     */
    void stop();

    /**
     * @brief Registers one descriptor for fixed-file ops; wraps `register_files()`.
     * @param descriptor descriptor to register.
     */
    void register_file(int descriptor);
    /**
     * @brief Clears one fixed-file slot, replacing it with a sentinel.
     * @warning `descriptor` is a slot index, not a raw descriptor; the name is a leftover.
     * @param descriptor the slot index to unregister.
     */
    void unregister_file(unsigned int descriptor) noexcept;

    /**
     * @brief Registers a batch of fds for fixed-file I/O in one shot.
     * @param fds descriptors to register; not retained after the call returns.
     * @throws std::system_error via `panic_on_err()` if registration fails.
     */
    void register_files(std::span<const int> fds);
    /**
     * @brief Swaps a subset of already-registered fixed files starting at `off`.
     * @param off slot offset to start updating at.
     * @param files replacement descriptors; not retained after the call returns.
     * @throws std::system_error via `panic_on_err()` if the update fails.
     */
    void register_files_update(unsigned off, std::span<int> files);
    /**
     * @brief Drops the entire fixed-file registration table.
     * @note Unlike its `register_*` siblings this never panics; check the result.
     * @return the raw syscall result: 0 on success, negative errno on failure.
     */
    int unregister_files() noexcept;

    /**
     * @brief Registers fixed buffers for `read_fixed()`/`write_fixed()` to reference by index.
     * @param iovecs buffer descriptors to register; not retained after the call returns.
     * @throws std::system_error via `panic_on_err()` if registration fails.
     */
    void register_buffers(std::span<const iovec> iovecs);
    /**
     * @brief Drops the entire fixed-buffer registration table.
     * @return the raw syscall result: 0 on success, negative errno on failure.
     */
    int unregister_buffers() noexcept;

    /**
     * @brief The backing platform context (io_uring ring or IOCP wrapper).
     * @return a mutable reference to `m_context`.
     */
    [[nodiscard]] SharedContext& context() noexcept
    {
        return m_context;
    }

    /**
     * @brief Const `context()` overload.
     * @return a const reference to `m_context`.
     */
    [[nodiscard]] const SharedContext& context() const noexcept
    {
        return m_context;
    }

    /**
     * @brief This handler's name, always `"Leverager"`.
     * @return `"Leverager"`.
     */
    [[nodiscard]] std::string_view get_name() const noexcept override
    {
        return "Leverager";
    }

    /**
     * @brief One `run()` pump per schedule, then reschedules itself; pumps forever once wired.
     * @return the callable the controller invokes for one pump-and-reschedule cycle.
     */
    shared::WorkerFunction on_execute() override
    {
        // pump one run() cycle, then re-queue this handler so it keeps getting scheduled
        // forever
        return [this]()
        {
            run();
            shared::this_handler::shedule();
        };
    }

    /**
     * @brief Cleanup hook: calls `stop()` when this handler is released from its controller.
     * @return the release callback.
     */
    shared::ReleaseFunction on_released() noexcept override
    {
        return [this]() noexcept
        {
            stop();
        };
    }

private:
    SharedContext m_context;

    bool m_running{false};
};

} // namespace io::base::leverage

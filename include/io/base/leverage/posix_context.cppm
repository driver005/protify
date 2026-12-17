module;

#include <cerrno>
#include <linux/time_types.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/uio.h>
#include <unistd.h>

export module io_base_leverage:posix_context;

import std;
import :types;
import :uring;
import :panic;
import :posix_pending_op;

export namespace io::base::leverage {

class Context
{
public:
    /**
     * @brief Builds the ring immediately; there is no lazy init.
     * @param entries submission queue depth to reserve.
     * @param flags io_uring setup flags (e.g. `liburing::SETUP_SQPOLL`).
     * @param wq_fd worker-queue fd to attach to, or 0 for a fresh one.
     * @throws std::system_error via `Panic{}.on_err()` if init fails.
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
     * @throws std::system_error via `Panic{}.on_err()` if the init call fails.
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
            Panic{}.on_err("queue_init_params", ret, false);
        }
        m_initialized = true;

        VerbosePrinter{}.print("Linux io_uring initialized");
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
     * @throws std::system_error via `Panic{}()` on `ENOMEM` even after a retry.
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
        Panic{}("liburing::io_uring_get_sqe", liburing::enomem);
    };

    /**
     * @brief Stamps SQE flags and hangs a heap `PendingOp` off the SQE's `user_data`.
     * @warning `release()` hands ownership to the SQE; an op that never completes leaks.
     * @param sqe the SQE to finish; its `io_uring_prep_*` call must already be filled in.
     * @param callback completion callback for the matching CQE.
     * @param iflags io_uring SQE flags (e.g. `IOSQE_IO_LINK`).
     */
    void
    submit_async(liburing::io_uring_sqe* sqe, completion_callback callback, std::uint8_t iflags) const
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
        liburing::ForEachCqe{}(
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

        VerbosePrinter{}.print("{}: Found {} cqe(s), looping...\n", __FILE__, m_cqe_count);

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

} // namespace io::base::leverage

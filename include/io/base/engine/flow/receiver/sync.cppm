export module io_base_engine:flow_receiver_sync;

import std;
import telemetry;
import shared;
import interfaces;
import :sonic;
import io_buffering;
import utils_errno_translator;

export namespace io::base::flow::sync {

template<typename Worker, typename Status, typename... Args>
    requires interfaces::io::SyncReceivable<Worker, Status, std::byte*, Args...>
class Receiver : public shared::HandlerBase
{
public:
    /**
     * @brief Builds a receiver with no read callback, starting closed.
     * @param worker worker whose fd it reads.
     */
    Receiver(Worker& worker, telemetry::TelemetryRef telemetry = {}) :
        m_worker{worker},
        m_on_read{nullptr},
        m_on_error{nullptr},
        m_stalled{false},
        m_closed{true},
        m_telemetry{telemetry}
    {
    }

    /**
     * @brief Builds a receiver with only the error callback, starting open.
     * @param worker worker whose fd it reads.
     * @param on_error read-failure callback.
     */
    Receiver(
        Worker& worker,
        shared::ErrorCallback on_error,
        telemetry::TelemetryRef telemetry = {}
    ) :
        m_worker{worker},
        m_on_read{nullptr},
        m_on_error{std::move(on_error)},
        m_stalled{false},
        m_closed{false},
        m_telemetry{telemetry}
    {
    }

    /**
     * @brief Builds a fully wired receiver and validates it via `build()`.
     * @param worker worker whose fd it reads.
     * @param on_read read completion callback.
     * @param on_error read-failure callback.
     */
    Receiver(
        Worker& worker,
        shared::ReadCallback on_read,
        shared::ErrorCallback on_error,
        telemetry::TelemetryRef telemetry = {}
    ) :
        m_worker{worker},
        m_on_read{std::move(on_read)},
        m_on_error{std::move(on_error)},
        m_stalled{false},
        m_closed{false},
        m_telemetry{telemetry}
    {
        build();
    }

    /** @brief Default destructor; sockets close explicitly via `set_closed()`. */
    ~Receiver() override = default;

    /** @brief Deleted; copying would double-own the buffer state. */
    Receiver(const Receiver&) = delete;
    /** @brief Deleted; same reasoning as the copy ctor. */
    Receiver& operator=(const Receiver&) = delete;
    /** @brief Deleted; the receiver is not movable. */
    Receiver(Receiver&& other) = delete;
    /** @brief Deleted; same reasoning as the move ctor. */
    Receiver& operator=(Receiver&& other) = delete;

    /**
     * @brief Sets the read callback.
     * @param on_read new read callback.
     */
    void add_on_read(shared::ReadCallback on_read)
    {
        m_on_read = std::move(on_read);
    }

    /**
     * @brief Sets the error callback.
     * @param on_error new error callback.
     */
    void add_on_error(shared::ErrorCallback on_error)
    {
        m_on_error = std::move(on_error);
    }

    /**
     * @brief Checks both callbacks are set; arms nothing.
     * @warning Call `resume()` separately to start reading.
     * @throws std::runtime_error if either callback is unset.
     */
    void build()
    {
        // Just a presence check — both callbacks gotta be wired, but nothing gets armed here,
        // that's resume()'s job.
        if (!m_on_read) {
            throw std::runtime_error("Read callback must be set before building the Receiver");
        }
        if (!m_on_error) {
            throw std::runtime_error("Error callback must be set before building the Receiver");
        }
    }

    /**
     * @brief Returns the handler's display name.
     * @return `"Receiver - Sync"`.
     */
    [[nodiscard]] std::string_view get_name() const noexcept override
    {
        return "Receiver - Sync";
    }

    /**
     * @brief Builds the per-turn work callback.
     * @return resume-or-release callable.
     */
    shared::WorkerFunction on_execute() override
    {
        return [this]()
        {
            const auto FILE_DESCRIPTOR = m_worker.get().get_fd();
            // Still open — arm another read and stay in the scheduler's rotation.
            if (resume()) {
                shared::this_handler::shedule();
            } else {
                // Closed — reschedule would spin forever competing for a scheduler slot with a
                // dead connection, so release() this contract instead and free the slot.
                m_telemetry.debug("io/recv", "fd {} releasing", FILE_DESCRIPTOR);
                shared::this_handler::release();
            }
        };
    }

    /**
     * @brief Builds the release callback; a flat no-op here.
     * @note Socket teardown belongs to `set_closed()`.
     * @return empty callback.
     */
    shared::ReleaseFunction on_released() noexcept override
    {
        return [this]() noexcept {};
    }

    /**
     * @brief Builds the exception handler for this receiver.
     * @return callback routed to `m_on_error`.
     */
    shared::ErrorHandler on_error() override
    {
        return [this](const std::exception_ptr& eptr)
        {
            // Nothing thrown, nothing to route.
            if (!eptr) {
                return;
            }
            // Rethrow to recover the real type and dispatch to m_on_error with the right code —
            // system errors get their real value, everything else falls to -1.
            try {
                std::rethrow_exception(eptr);
            } catch (const std::system_error& e) {
                m_telemetry.warning(
                    "io/recv",
                    "fd {} sys error: {} ({})",
                    m_worker.get().get_fd(),
                    e.what(),
                    e.code().value()
                );
                m_telemetry.event(
                    "io.recv.sys_error",
                    {{"fd", std::to_string(m_worker.get().get_fd())},
                     {"error", e.what()},
                     {"code", std::to_string(e.code().value())}}
                );
                m_on_error(m_worker.get().get_fd(), e.code().value());
            } catch (const std::exception& e) {
                m_telemetry.warning(
                    "io/recv",
                    "fd {} exception: {}",
                    m_worker.get().get_fd(),
                    e.what()
                );
                m_telemetry.event(
                    "io.recv.exception",
                    {{"fd", std::to_string(m_worker.get().get_fd())}, {"error", e.what()}}
                );
                m_on_error(m_worker.get().get_fd(), -1);
            } catch (...) {
                m_telemetry.warning("io/recv", "fd {} unknown exception", m_worker.get().get_fd());
                m_telemetry.event(
                    "io.recv.unknown_exception",
                    {{"fd", std::to_string(m_worker.get().get_fd())}}
                );
                m_on_error(m_worker.get().get_fd(), -1);
            }
        };
    }

    /**
     * @brief Attempts a sync read when open and not mid-read.
     * @note `m_stalled` only guards re-entrancy, unlike the async fatal flag.
     * @return true when open, false when closed.
     */
    bool resume()
    {
        // Closed is a hard no — don't even try.
        if (m_closed) {
            return false;
        }
        // Only kick off a new read if one isn't already in flight (re-entrancy guard).
        if (!m_stalled) {
            m_stalled = true;
            arm_read();
        }
        return true;
    }

    /** @brief Marks the receiver closed, making `resume()` a no-op. */
    void set_closed() noexcept
    {
        m_closed = true;
    }

    /**
     * @brief Reports whether a read is in flight.
     * @return true while mid-read.
     */
    [[nodiscard]] bool get_stalled() const noexcept
    {
        return m_stalled;
    }

    /** @brief Reports whether the receiver is closed. */
    [[nodiscard]] bool get_closed() const noexcept
    {
        return m_closed;
    }

private:
    /**
     * @brief Runs `sync_receive()` and dispatches on its status.
     * @note Every branch resets `m_stalled`, so the next resume works.
     */
    void arm_read()
    {
        const auto FILE_DESCRIPTOR = m_worker.get().get_fd();
        // Guard against reading on an already-closed receiver.
        if (m_closed) {
            m_telemetry.warning("io/recv", "fd {} read on closed", FILE_DESCRIPTOR);
            m_telemetry.event(
                "io.recv.read_on_closed",
                {{"fd", std::to_string(FILE_DESCRIPTOR)}}
            );
            m_stalled = false;
            return;
        }

        // RAII guard for the buffer slot — every exit path must drop the reference acquire()
        // handed out, otherwise the BufferNode leaks. Disarm the guard on the success path
        // because notify_read() itself drops exactly this reference.
        class SlotGuard
        {
        public:
            ::io::buffering::BufferWriter& pool;
            ::io::buffering::NodeReader* slot;

            ~SlotGuard()
            {
                if (slot != nullptr) {
                    pool.release(slot);
                }
            }

            void disarm() noexcept
            {
                slot = nullptr;
            }
        };

        // Grab a buffer slot and do the actual blocking-ish sync receive call.
        auto* slot = m_pool.acquire();
        SlotGuard guard{m_pool, slot};

        // Read starting at the slot's *written* offset, not at the node base. acquire() reuses
        // the tail node when it still has room, so a short read followed by a reuse would
        // otherwise overwrite the bytes already buffered and desync the chain from size().
        auto [result, status] = m_worker.get().sync_receive(
            slot->get_data(),
            static_cast<unsigned>(slot->get_limit()),
            slot->get_written()
        );

        // Dispatch on what actually happened: real data forwards to m_on_read, a would-block
        // just backs off quietly, and anything else (error/disconnect/timeout) closes the
        // receiver and reports through m_on_error.
        switch (status.get_status()) {
            case socket::VALUES::VALID:
                {
                    const auto BYTES = static_cast<std::size_t>(result);

                    m_telemetry.debug("io/recv", "fd {} rx {} bytes", FILE_DESCRIPTOR, BYTES);

                    // notify_read() drops the slot reference; disarm the guard so it doesn't
                    // double-release.
                    guard.disarm();
                    m_pool.notify_read(slot, BYTES);
                    m_on_read(m_pool.get_view());
                    m_stalled = false;
                    return;
                }
            case socket::VALUES::NON_BLOCKING_WOULD_HAVE_BLOCKED:
                // Guard releases the slot on the way out — no bytes landed.
                m_stalled = false;
                return;
            case socket::VALUES::ERRORED:
            case socket::VALUES::CLEANLY_DISCONNECTED:
            case socket::VALUES::TIMED_OUT:
                {
                    m_telemetry.warning(
                        "io/recv",
                        "fd {} read error: {} ({})",
                        FILE_DESCRIPTOR,
                        status.get_error_code(),
                        utils::ErrnoTranslator{}.describe_errno(status.get_error_code())
                    );
                    m_telemetry.event(
                        "io.recv.read_error",
                        {{"fd", std::to_string(FILE_DESCRIPTOR)},
                         {"error_code", std::to_string(status.get_error_code())},
                         {"error",
                          std::string{
                              utils::ErrnoTranslator{}.describe_errno(status.get_error_code())
                          }}}
                    );
                    // Guard releases the slot on the way out — no bytes landed.
                    m_closed = true;
                    m_on_error(FILE_DESCRIPTOR, status.get_error_code());
                    return;
                }
        }
    }

    std::reference_wrapper<Worker> m_worker;
    ::io::buffering::BufferWriter m_pool;
    shared::ReadCallback m_on_read;
    shared::ErrorCallback m_on_error;
    bool m_stalled;
    bool m_closed;
    telemetry::TelemetryRef m_telemetry;
};

static_assert(
    interfaces::io::
        SyncReceivable<socket::Socket<socket::Protocol::TCP>, socket::SocketStatus, std::byte*>
);

} // namespace io::base::flow::sync

export module io_base_engine:flow_sender_sync;

import std;
import telemetry;
import interfaces;
import io_buffering;
import io_base_leverage;
import :sonic;
import shared;
import utils_errno_translator;

export namespace io::base::flow::sync {

template<typename Worker, typename Status, typename... Args>
    requires interfaces::io::SyncSendable<Worker, Status, Args...>
class Sender : public shared::HandlerBase
{
public:
    /**
     * @brief Builds a sender with no error callback, starting open.
     * @param worker worker whose fd it writes.
     */
    Sender(Worker& worker, telemetry::Telemetry& telemetry) :
        m_worker{worker},
        m_on_error{nullptr},
        m_stalled{false},
        m_closed{false},
        m_telemetry{&telemetry}
    {
    }

    /**
     * @brief Builds a wired sender and validates it via `build()`.
     * @param worker worker whose fd it writes.
     * @param on_error write-failure callback.
     */
    Sender(
        Worker& worker,
        shared::ErrorCallback on_error,
        telemetry::Telemetry& telemetry
    ) :
        m_worker{worker},
        m_on_error{std::move(on_error)},
        m_stalled{false},
        m_closed{false},
        m_telemetry{&telemetry}
    {
        build();
    }

    /** @brief Default destructor; sockets close explicitly via `set_closed()`. */
    ~Sender() override = default;

    /** @brief Deleted; copying would double-own the outbound buffer state. */
    Sender(const Sender&) = delete;
    /** @brief Deleted; same reasoning as the copy ctor. */
    Sender& operator=(const Sender&) = delete;
    /** @brief Deleted; the sender is not movable. */
    Sender(Sender&&) = delete;
    /** @brief Deleted; same reasoning as the move ctor. */
    Sender& operator=(Sender&&) = delete;

    /**
     * @brief Sets the error callback.
     * @param on_error new error callback.
     */
    void add_on_error(shared::ErrorCallback on_error) &
    {
        m_on_error = std::move(on_error);
    }

    /**
     * @brief Checks the error callback is set; attaches nothing.
     * @throws std::runtime_error if the callback is unset.
     */
    void build()
    {
        // Pure presence check — doesn't attach or arm anything on the sync path.
        if (!m_on_error) {
            throw std::runtime_error("Error callback must be set before building the Sender");
        }
    }

    /**
     * @brief Queues a buffer for sending; transmission happens later.
     * @param slot buffer to enqueue.
     */
    void send(::io::buffering::BufferNode slot)
    {
        m_telemetry->debug(
            "io/send",
            "fd {} enqueue {} bytes",
            m_worker.get().get_fd(),
            slot.get_written()
        );
        m_pool.push(std::move(slot));
    }

    /**
     * @brief Returns the handler's display name.
     * @return `"Sender - Sync"`.
     */
    [[nodiscard]] std::string_view get_name() const noexcept override
    {
        return "Sender - Sync";
    }

    /**
     * @brief Builds the per-turn work callback.
     * @return resume-or-release callable.
     */
    shared::WorkerFunction on_execute() override
    {
        return [this]()
        {
            const auto DESCRIPTOR = m_worker.get().get_fd();
            // Still open — attempt the next write and stay in the scheduler's rotation.
            if (resume()) {
                shared::this_handler::shedule();
            } else {
                // Closed — reschedule would spin forever competing for a scheduler slot with a
                // dead connection, so release() this contract instead and free the slot.
                m_telemetry->debug("io/send", "fd {} releasing", DESCRIPTOR);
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
     * @brief Builds the exception handler for this sender.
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
            // Rethrow to recover the real type and route to m_on_error accordingly.
            try {
                std::rethrow_exception(eptr);
            } catch (const std::system_error& e) {
                m_telemetry->warning(
                    "io/send",
                    "fd {} sys error: {} ({})",
                    m_worker.get().get_fd(),
                    e.what(),
                    e.code().value()
                );
                m_telemetry->event(
                    "io.send.sys_error",
                    {{"fd", std::to_string(m_worker.get().get_fd())},
                     {"error", e.what()},
                     {"code", std::to_string(e.code().value())}}
                );
                m_on_error(m_worker.get().get_fd(), e.code().value());
            } catch (const std::exception& e) {
                m_telemetry->warning(
                    "io/send",
                    "fd {} exception: {}",
                    m_worker.get().get_fd(),
                    e.what()
                );
                m_telemetry->event(
                    "io.send.exception",
                    {{"fd", std::to_string(m_worker.get().get_fd())}, {"error", e.what()}}
                );
                m_on_error(m_worker.get().get_fd(), -1);
            } catch (...) {
                m_telemetry->warning("io/send", "fd {} unknown exception", m_worker.get().get_fd());
                m_telemetry->event(
                    "io.send.unknown_exception",
                    {{"fd", std::to_string(m_worker.get().get_fd())}}
                );
                m_on_error(m_worker.get().get_fd(), -1);
            }
        };
    }

    /**
     * @brief Returns a callback that enqueues writes via `send()`.
     * @return submitter callback.
     */
    shared::SendCallback get_submitter()
    {
        return [this](::io::buffering::BufferNode&& node)
        {
            this->send(std::move(node));
        };
    }

    /**
     * @brief Attempts a sync write when open and not mid-write.
     * @note `m_stalled` only guards re-entrancy, not a permanent give-up flag.
     * @return true when open, false when closed.
     */
    bool resume()
    {
        // Closed sender never resumes.
        if (m_closed) {
            return false;
        }
        // Only kick off a new write if one isn't already mid-flight.
        if (!m_stalled) {
            m_stalled = true;
            arm_write();
        }
        return true;
    }

    /** @brief Marks the sender closed, making `resume()` a no-op. */
    void set_closed() noexcept
    {
        m_closed = true;
    }

    /**
     * @brief Reports whether a write is in flight.
     * @return true while mid-write.
     */
    [[nodiscard]] bool get_stalled() const noexcept
    {
        return m_stalled;
    }

    /** @brief Reports whether the sender is closed. */
    [[nodiscard]] bool get_closed() const noexcept
    {
        return m_closed;
    }

    /**
     * @brief Reports whether the error callback is unset.
     * @warning Inverted: true means no callback is wired.
     * @return true when `m_on_error` is empty.
     */
    [[nodiscard]] bool has_on_error() const noexcept
    {
        return !m_on_error;
    }

    /**
     * @brief Reports whether the outbound queue is empty.
     * @return true when idle.
     */
    [[nodiscard]] bool is_idle() noexcept
    {
        return m_pool.get_view().empty();
    }

private:
    /**
     * @brief Runs `sync_send()` and dispatches on its status.
     * @note Every branch resets `m_stalled`, so the next resume works.
     */
    void arm_write()
    {
        const auto DESCRIPTOR = m_worker.get().get_fd();
        // Guard against writing on an already-closed sender.
        if (m_closed) {
            m_telemetry->warning("io/send", "fd {} write on closed", DESCRIPTOR);
            m_telemetry->event("io.send.write_on_closed", {{"fd", std::to_string(DESCRIPTOR)}});
            m_stalled = false;
            return;
        }

        // Nothing queued to send — bail without touching the socket.
        auto& view = m_pool.get_view();
        auto [data, size] = view.front();

        if ((data == nullptr) || size == 0) {
            m_stalled = false;
            return;
        }

        // Actually attempt the sync send.
        m_telemetry->debug("io/send", "fd {} tx attempt {} bytes", DESCRIPTOR, size);

        auto [result, status] = m_worker.get().sync_send(data, size);

        // Dispatch on outcome: valid consumes the sent bytes, would-block backs off quietly,
        // anything else (error/disconnect/timeout) closes the sender and reports it.
        switch (status.get_status()) {
            case socket::VALUES::VALID:
                {
                    m_telemetry->debug("io/send", "fd {} tx {} bytes", DESCRIPTOR, result);
                    view.consume(result);
                    m_stalled = false;
                    return;
                }
            case socket::VALUES::NON_BLOCKING_WOULD_HAVE_BLOCKED:
                {
                    m_stalled = false;
                    return;
                }
            case socket::VALUES::ERRORED:
            case socket::VALUES::CLEANLY_DISCONNECTED:
            case socket::VALUES::TIMED_OUT:
                m_telemetry->warning(
                    "io/send",
                    "fd {} send error: {} ({})",
                    DESCRIPTOR,
                    status.get_error_code(),
                    utils::ErrnoTranslator::describe_errno(status.get_error_code())
                );
                m_telemetry->event(
                    "io.send.send_error",
                    {{"fd", std::to_string(DESCRIPTOR)},
                     {"error_code", std::to_string(status.get_error_code())},
                     {"error",
                      std::string{utils::ErrnoTranslator::describe_errno(status.get_error_code())}}}
                );
                m_closed = true;
                m_on_error(DESCRIPTOR, status.get_error_code());
                return;
        }
    }

    std::reference_wrapper<Worker> m_worker;
    ::io::buffering::BufferWriter m_pool;
    shared::ErrorCallback m_on_error;
    bool m_stalled;
    bool m_closed;
    telemetry::Telemetry* m_telemetry{nullptr};
};

static_assert(
    interfaces::io::SyncSendable<socket::Socket<socket::Protocol::TCP>, socket::SocketStatus>
);

} // namespace io::base::flow::sync

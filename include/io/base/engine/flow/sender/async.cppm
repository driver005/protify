module;

#include <cerrno>

export module io_base_engine:flow_sender_async;

import std;
import telemetry;
import interfaces;
import io_buffering;
import :sonic;
import shared;

export namespace io::base::flow::async {

template<typename Worker, typename Status, typename... Args>
    requires interfaces::io::IoAsyncSend<Worker, Status, Args...>
class Sender : public shared::HandlerBase
{
public:
    /**
     * @brief Builds a sender with no error callback, unarmed.
     * @param worker worker whose fd it writes.
     */
    Sender(Worker& worker, telemetry::Telemetry& telemetry) :
        m_worker{worker},
        m_on_error{nullptr},
        m_fatal{false},
        m_telemetry{&telemetry}
    {
    }

    /**
     * @brief Builds a fully wired sender and attaches it at once.
     * @param worker worker whose fd it writes.
     * @param on_error fatal write-error callback.
     */
    Sender(
        Worker& worker,
        shared::ErrorCallback on_error,
        telemetry::Telemetry& telemetry
    ) :
        m_worker{worker},
        m_on_error{std::move(on_error)},
        m_fatal{false},
        m_telemetry{&telemetry}
    {
        attach();
    }

    /** @brief Default destructor; teardown runs via `on_released()`. */
    ~Sender() override = default;

    /** @brief Deleted; a live outbound queue is not copyable. */
    Sender(const Sender&) = delete;
    /** @brief Deleted; same reasoning as the copy ctor. */
    Sender& operator=(const Sender&) = delete;
    /** @brief Deleted; lambdas capture `this`, so moving would dangle. */
    Sender(Sender&&) = delete;
    /** @brief Deleted; same `this`-capture reasoning as the move ctor. */
    Sender& operator=(Sender&&) = delete;

    /**
     * @brief Sets the error callback.
     * @param on_error new error callback.
     */
    void add_on_error(shared::ErrorCallback on_error)
    {
        m_on_error = std::move(on_error);
    }

    /**
     * @brief Validates the error callback, then attaches.
     * @throws std::runtime_error if the callback is unset.
     */
    void build()
    {
        // Error callback's mandatory — bail loud if it's missing.
        if (!m_on_error) {
            throw std::runtime_error("Error callback must be set before building the Sender");
        }
        // Callback confirmed — safe to attach to the reactor.
        attach();
    }

    /**
     * @brief Queues a buffer for sending; nothing is written yet.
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
     * @return `"Sender - Async"`.
     */
    [[nodiscard]] std::string_view get_name() const noexcept override
    {
        return "Sender - Async";
    }

    /**
     * @brief Builds the per-turn work callback.
     * @return resume-or-release callable.
     */
    shared::WorkerFunction on_execute() override
    {
        return [this]()
        {
            // Keep pumping writes while alive, release once fatally stalled.
            if (resume()) {
                m_telemetry->debug("io/send", "fd {} rescheduled", m_worker.get().get_fd());
                shared::this_handler::shedule();
            } else {
                m_telemetry->debug("io/send", "fd {} releasing", m_worker.get().get_fd());
                shared::this_handler::release();
            }
        };
    }

    /**
     * @brief Builds the release callback.
     * @return detach-and-close callable.
     */
    shared::ReleaseFunction on_released() noexcept override
    {
        return [this]() noexcept
        {
            // Off the reactor first, then tear the socket down.
            detach();
            m_worker.get().async_close();
        };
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
            // Rethrow to recover the real type and route to m_on_error with the right code.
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
     * @brief Attempts another async write unless dead.
     * @note `m_fatal` never resets on this object.
     * @return true when scheduled, false when stalled.
     */
    bool resume()
    {
        // No resurrecting a fatally-stalled sender.
        if (m_fatal) {
            return false;
        }
        // Otherwise attempt the next write.
        arm_write();
        return true;
    }

    /** @brief Attaches the worker's fd to the async reactor. */
    void attach()
    {
        m_worker.get().attach();
    }

    /** @brief Detaches the worker's fd from the async reactor. */
    void detach()
    {
        m_worker.get().detach();
    }

    /**
     * @brief Reports whether a fatal write error stalled this sender.
     * @return true when dead.
     */
    [[nodiscard]] bool get_stalled() const noexcept
    {
        return m_fatal;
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

private:
    /**
     * @brief Pops the outbound queue and kicks off an async write.
     * @warning The completion lambda holds a raw `this`; outlive every in-flight write.
     */
    void arm_write()
    {
        const auto FD = m_worker.get().get_fd();
        // Peek the front of the outbound queue — nothing queued means nothing to send.
        auto [data, size] = m_pool.get_view().front();

        if (data == nullptr || size == 0) {
            return;
        }

        // Fire the async write, wiring the completion lambda to hand the result back to
        // on_write_complete() once it lands.
        m_telemetry->debug("io/send", "fd {} tx attempt {} bytes", FD, size);
        m_worker.get().async_send(
            data,
            static_cast<unsigned>(size),
            [this](int result) mutable
            {
                on_write_complete(result);
            }
        );
    }

    /**
     * @brief Handles write completion.
     * @param result bytes written, or a negative errno.
     */
    void on_write_complete(int result)
    {
        const auto FD = m_worker.get().get_fd();
        // Transient would-block — nothing consumed, just try again next time round.
        if (result == -EAGAIN || result == -EWOULDBLOCK) {
            m_telemetry->debug("io/send", "fd {} would block, reschedule", FD);
            return;
        }

        // Any other negative result is a real, fatal send error.
        if (result < 0) {
            const auto ERROR_CODE = -result;
            m_telemetry->warning("io/send", "fd {} send error: {}", FD, ERROR_CODE);
            m_telemetry->event(
                "io.send.send_error",
                {{"fd", std::to_string(FD)}, {"error_code", std::to_string(ERROR_CODE)}}
            );
            m_fatal = true;
            m_on_error(FD, ERROR_CODE);
            return;
        }

        // Success — drop the bytes that actually made it off the front of the queue.
        m_telemetry->debug("io/send", "fd {} tx {} bytes", FD, result);
        m_pool.get_view().consume(result);
    }

    std::reference_wrapper<Worker> m_worker;
    ::io::buffering::BufferWriter m_pool;
    shared::ErrorCallback m_on_error;
    bool m_fatal;
    telemetry::Telemetry* m_telemetry{nullptr};
};

static_assert(
    interfaces::io::AsyncSendable<socket::Socket<socket::Protocol::TCP>, socket::SocketStatus>
);

} // namespace io::base::flow::async

export module io_base_engine:flow_receiver_async;

import std;
import telemetry;
import shared;
import interfaces;
import :sonic;
import io_buffering;

export namespace io::base::flow::async {

template<typename Worker, typename Status, typename... Args>
    requires interfaces::io::AsyncReceivable<Worker, Status, std::byte*, Args...>
class Receiver : public shared::HandlerBase
{
public:
    /**
     * @brief Builds a receiver with no callbacks wired yet.
     * @param worker worker whose fd it reads.
     */
    Receiver(Worker& worker, telemetry::Telemetry& telemetry) :
        m_worker{worker},
        m_on_read{nullptr},
        m_on_error{nullptr},
        m_fatal{false},
        m_telemetry{&telemetry}
    {
    }

    /**
     * @brief Builds a fully wired receiver and attaches it at once.
     * @param worker worker whose fd it reads.
     * @param on_read read completion callback.
     * @param on_error fatal-error callback.
     */
    Receiver(
        Worker& worker,
        shared::ReadCallback on_read,
        shared::ErrorCallback on_error,
        telemetry::Telemetry& telemetry
    ) :
        m_worker{worker},
        m_on_read{std::move(on_read)},
        m_on_error{std::move(on_error)},
        m_fatal{false},
        m_telemetry{&telemetry}
    {
        attach();
    }

    /** @brief Default destructor; teardown runs via `on_released()`, not here. */
    ~Receiver() override = default;

    /** @brief Deleted; a live buffer pool mid-flight is not copyable. */
    Receiver(const Receiver&) = delete;
    /** @brief Deleted; same reasoning as the copy ctor. */
    Receiver& operator=(const Receiver&) = delete;
    /** @brief Deleted; lambdas capture `this`, so moving would dangle. */
    Receiver(Receiver&&) = delete;
    /** @brief Deleted; same `this`-capture reasoning as the move ctor. */
    Receiver& operator=(Receiver&&) = delete;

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
     * @brief Validates the callbacks and attaches to the worker.
     * @throws std::runtime_error if either callback is unset.
     */
    void build()
    {
        // Both callbacks gotta be wired before this thing's usable — bail loud if either's missing.
        if (!m_on_read) {
            throw std::runtime_error("Read callback must be set before building the Receiver");
        }
        if (!m_on_error) {
            throw std::runtime_error("Error callback must be set before building the Receiver");
        }
        // Callbacks confirmed present — safe to attach to the reactor now.
        attach();
    }

    /**
     * @brief Returns the handler's display name.
     * @return `"Receiver - Async"`.
     */
    [[nodiscard]] std::string_view get_name() const noexcept override
    {
        return "Receiver - Async";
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
            // Still alive — arm another read and stay in the scheduler's rotation.
            if (resume()) {
                m_telemetry->debug("io/recv", "fd {} rescheduled", DESCRIPTOR);
                shared::this_handler::shedule();
            } else {
                // Fatal error already hit — nothing left to do but release this handler.
                m_telemetry->debug("io/recv", "fd {} releasing", DESCRIPTOR);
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
            // Pull the fd off the reactor before tearing the socket down underneath it.
            detach();
            m_worker.get().async_close();
        };
    }

    /**
     * @brief Builds the exception handler for this receiver.
     * @return callback routed to `m_on_error`.
     */
    shared::ErrorHandler on_error() override
    {
        return [this](const std::exception_ptr& eptr)
        {
            const auto DESCRIPTOR = m_worker.get().get_fd();
            // Nothing actually thrown — nothing to do.
            if (!eptr) {
                return;
            }
            // Rethrow to recover the concrete exception type, then route by specificity: system
            // errors carry a real error code, anything else just gets -1.
            try {
                std::rethrow_exception(eptr);
            } catch (const std::system_error& e) {
                m_telemetry->warning(
                    "io/recv",
                    "fd {} sys error: {} (code: {})",
                    DESCRIPTOR,
                    e.what(),
                    e.code().value()
                );
                m_telemetry->event(
                    "io.recv.sys_error",
                    {{"fd", std::to_string(DESCRIPTOR)},
                     {"error", e.what()},
                     {"code", std::to_string(e.code().value())}}
                );
                m_on_error(DESCRIPTOR, e.code().value());
            } catch (const std::exception& e) {
                m_telemetry->warning("io/recv", "fd {} exception: {}", DESCRIPTOR, e.what());
                m_telemetry->event(
                    "io.recv.exception",
                    {{"fd", std::to_string(DESCRIPTOR)}, {"error", e.what()}}
                );
                m_on_error(DESCRIPTOR, -1);
            } catch (...) {
                m_telemetry->warning("io/recv", "fd {} unknown exception", DESCRIPTOR);
                m_telemetry->event(
                    "io.recv.unknown_exception",
                    {{"fd", std::to_string(DESCRIPTOR)}}
                );
                m_on_error(DESCRIPTOR, -1);
            }
        };
    }

    /**
     * @brief Arms another async read unless already dead.
     * @note `m_fatal` is permanent; no reset exists on this class.
     * @return true when scheduled, false when stalled.
     */
    bool resume()
    {
        // Once fatal there's no coming back — say so and let the caller release.
        if (m_fatal) {
            return false;
        }

        // Still good — queue up the next read.
        arm_read();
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
     * @brief Reports whether a fatal error stalled this receiver.
     * @return true when dead.
     */
    [[nodiscard]] bool get_stalled() const noexcept
    {
        return m_fatal;
    }

private:
    /**
     * @brief Acquires a buffer slot and kicks off an async read.
     * @warning The completion lambda holds a raw `this`; outlive every in-flight read.
     */
    void arm_read()
    {
        // Grab a free buffer slot from the pool to read into.
        auto* slot = m_pool.acquire();
        // Fire the actual async read, wiring the completion lambda to hand the result back to
        // on_read_complete() once io_uring reports it's done.
        m_worker.get().async_read(
            slot->get_data(),
            static_cast<unsigned>(slot->get_limit()),
            0,
            [this, slot](int result) mutable
            {
                on_read_complete(slot, result);
            }
        );
    }

    /**
     * @brief Handles read completion: fatal on error, view forwarded on success.
     * @param node slot the read landed in.
     * @param result byte count, `<= 0` on error.
     */
    void on_read_complete(::io::buffering::NodeReader* node, int result)
    {
        const auto DESCRIPTOR = m_worker.get().get_fd();
        // `result <= 0` means the read failed — flip fatal for good and report it, no retrying.
        if (result <= 0) {
            m_telemetry->warning("io/recv", "fd {} read error: {}", DESCRIPTOR, result);
            m_telemetry->event(
                "io.recv.read_error",
                {{"fd", std::to_string(DESCRIPTOR)}, {"result", std::to_string(result)}}
            );
            m_fatal = true;
            m_on_error(DESCRIPTOR, -result);
            return;
        }

        // Success — tell the buffer pool how many bytes actually landed, then forward the view
        // to whoever's consuming reads.
        const auto BYTES = static_cast<std::size_t>(result);

        m_telemetry->debug("io/recv", "fd {} rx {} bytes", DESCRIPTOR, BYTES);

        m_pool.notify_read(node, BYTES);
        m_on_read(m_pool.get_view());
    }

    std::reference_wrapper<Worker> m_worker;
    ::io::buffering::BufferWriter m_pool;
    shared::ReadCallback m_on_read;
    shared::ErrorCallback m_on_error;
    bool m_fatal;
    telemetry::Telemetry* m_telemetry{nullptr};
};

static_assert(
    interfaces::io::
        AsyncReceivable<socket::Socket<socket::Protocol::TCP>, socket::SocketStatus, std::byte*>
);

} // namespace io::base::flow::async

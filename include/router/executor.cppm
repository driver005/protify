export module router:executor;

import std;
import interfaces;
import shared;
import :router;

export namespace router {

/**
 * @brief Async request executor: the http/2 dispatch enqueues and returns, a worker drains.
 * @note Queued `IRequest`/`IResponse` are references into live per-stream session objects.
 * @note Those references stay valid only while the connection is up during the match.
 */
class RouterExecutor : public shared::HandlerBase
{
public:
    /**
     * @brief Binds the executor to the route table it dispatches against.
     * @param route_handler the built `RouteHandler`; must outlive this executor.
     */
    explicit RouterExecutor(RouteHandler<>* route_handler) noexcept :
        m_route_handler{route_handler}
    {
    }

    /**
     * @brief Installs the callback `enqueue()` fires to wake the contract when idle.
     * @param wake the wake callback; leaving it unset means enqueue never wakes anyone.
     */
    void set_wake(std::move_only_function<void()> wake) noexcept
    {
        m_wake = std::move(wake);
    }

    /// @brief Name this handler registers under.
    [[nodiscard]] std::string_view get_name() const noexcept override
    {
        return "router_executor";
    }

    /**
     * @brief Queues a request and wakes the contract on the idle-to-work transition.
     * @param req a reference into the live stream, valid until its match completes.
     * @param res the response to fill in; same lifetime as `req`.
     * @param send the stream's reply callback, invoked by the handler or the 404 path.
     * @note Called on the receiver thread; it returns right after queueing.
     */
    void enqueue(
        interfaces::io::IRequest& req,
        interfaces::io::IResponse& res,
        std::function<void()> send
    )
    {
        std::lock_guard lock{m_pending_mutex};
        // Wake only on the idle->work transition, and not during a reentrant push.
        const bool was_idle = m_pending.empty();
        m_pending.push(PendingRequest{.req = &req, .res = &res, .send = std::move(send)});
        if (was_idle && !m_executing && m_wake) {
            m_wake();
        }
    }

    /**
     * @brief Checks whether the executor has no queued or in-flight work.
     * @return true if the queue is empty and nothing is being matched.
     */
    [[nodiscard]] bool is_idle() const noexcept
    {
        std::lock_guard lock{m_pending_mutex};
        return m_pending.empty() && !m_executing;
    }

    /**
     * @brief Pops one queued request, runs `match()`, and reschedules if more remain.
     * @return the callable the contract worker invokes on schedule.
     * @note A routing miss becomes a 404; an empty queue quietly leaves the executor idle.
     */
    shared::WorkerFunction on_execute() override
    {
        return [this]()
        {
            PendingRequest pending;
            {
                std::lock_guard lock{m_pending_mutex};
                if (m_pending.empty()) {
                    return;
                }
                pending = std::move(m_pending.front());
                m_pending.pop();
                m_executing = true;
            }

            // Route + run the handler; a routing miss (match() throws) becomes a 404.
            auto method = interfaces::io::types::MethodCodec::parse(pending.req->get_method());
            try {
                m_route_handler->match(
                    method,
                    pending.req->get_path(),
                    *pending.req,
                    *pending.res,
                    pending.send
                );
            } catch (const std::runtime_error&) {
                pending.res->set_status(interfaces::io::types::Status::NOT_FOUND);
                pending.send();
            }

            bool has_more = false;
            {
                std::lock_guard lock{m_pending_mutex};
                m_executing = false;
                has_more = !m_pending.empty();
            }
            if (has_more) {
                shared::this_handler::shedule();
            }
        };
    }

private:
    class PendingRequest
    {
    public:
        interfaces::io::IRequest* req{nullptr};
        interfaces::io::IResponse* res{nullptr};
        std::function<void()> send;
    };

    RouteHandler<>* m_route_handler;
    std::queue<PendingRequest> m_pending;
    mutable std::mutex m_pending_mutex;
    std::move_only_function<void()> m_wake;
    // True while on_execute() is running a popped request, so a reentrant enqueue() doesn't
    // wake.
    bool m_executing{false};
};

} // namespace router

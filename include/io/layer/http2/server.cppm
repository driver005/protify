export module io_layer_http2:server;

import std;
import shared;
import interfaces;
import config;
import router;
import telemetry;
import contract;
import io_base_engine;
import io_base_leverage;

import :extension;
import :flow;
import :request;



export namespace io::layer::http2 {

class Server
{
public:
    /**
     * @brief Builds an empty server: no routes, no flows, empty extension registry.
     */
    Server(telemetry::TelemetryRef telemetry = {}) :
        m_telemetry{telemetry}
    {
    }

    /**
     * @brief Defaulted: `m_flows` are all `unique_ptr`s and clean themselves up.
     */
    ~Server() = default;

    /**
     * @brief Registers an extension into this server's registry, before it accepts connections.
     * @param extension the extension to register; null is a no-op.
     */
    void register_extension(std::shared_ptr<IHttpExtension> extension)
    {
        m_extension_registry.add_extension(std::move(extension));
    }

    /**
     * @brief Deleted: copying would duplicate every live connection's flow state.
     */
    Server(const Server&) = delete;
    /**
     * @brief Deleted, same reasoning as the copy ctor.
     */
    Server& operator=(const Server&) = delete;

    /**
     * @brief Deleted: moving isn't wired up for this type either.
     */
    Server(Server&&) = delete;
    /**
     * @brief Deleted, matching the move ctor.
     */
    Server& operator=(Server&&) = delete;

    /**
     * @brief Compiles the route table from a router context and wires up the dispatch lambda.
     * @warning An unchecked `static_cast` from `void*`: the wrong pointer is plain UB.
     * @param router_ctx must really point at a `router::RouterContext<>`.
     */
    void build(void* router_ctx)
    {
        auto* router = static_cast<router::RouterContext<>*>(router_ctx);
        build(router::RouterCompiler::build(std::move(*router)));
    }

    /**
     * @brief Builds from an already-compiled `RouteHandler` and wires up the dispatch lambda.
     * @note The seam `protify` uses: compile own routes (middleware included), hand it over.
     * @param handler the compiled route handler, consumed by move.
     */
    void build(router::RouteHandler<>&& handler)
    {
        m_server.emplace(std::move(handler));
        m_executor.emplace(&*m_server);
        m_dispatch = [this](
                         interfaces::io::IRequest& req,
                         interfaces::io::IResponse& res,
                         std::function<void()> send
                     )
        {
            // Guard — no executor (never built) means nothing to dispatch to, return a 503.
            if (!m_executor) {
                constexpr std::string_view BODY = R"({"error":"Service Unavailable"})";
                std::vector<std::byte> body;
                body.reserve(BODY.size());
                for (char ch: BODY) {
                    body.push_back(static_cast<std::byte>(ch));
                }
                res.set_status(interfaces::io::types::Status::SERVICE_UNAVAILABLE);
                res.add_header(interfaces::io::types::Token::CONTENT_TYPE, "application/json");
                res.set_body(std::move(body));
                send();
                return;
            }
            m_executor->enqueue(req, res, std::move(send));
        };
    }

    /**
     * @brief The async request executor bound to this server's route table.
     * @warning Only valid after `build()` has run; dereferencing an empty optional is UB.
     * @return reference to the executor.
     */
    [[nodiscard]] router::RouterExecutor& executor() noexcept
    {
        return *m_executor;
    }

    /**
     * @brief Spins up a `ServerFlow` for a newly-accepted connection and returns its read callback.
     * @note Satisfies `ServerConcept` structurally; not an `override`, `Server` inherits nothing.
     * @param send callback the flow uses to push bytes out for this connection.
     * @param close callback the flow uses to tear this connection down.
     * @return the read callback for every subsequent inbound chunk on this connection.
     */
    [[nodiscard]] ::shared::ReadCallback
    on_connect(::shared::SendCallback send, ::shared::CloseCallback close)
    {
        return m_flows
            .emplace_back(
                std::make_unique<ServerFlow>(
                    std::move(send),
                    std::move(close),
                    m_extension_registry,
                    m_dispatch,
                    m_telemetry
                )
            )
            ->on_read();
    }

    /**
     * @brief GOAWAYs every session, then waits up to 5s for all connections to drain.
     * @note Does not clear `m_flows`; closed flows are destroyed with the `Server`.
     * @warning The bounded drain means a stuck stream can't wedge shutdown forever.
     */
    void close() noexcept
    {
        mark_closed();

        // Bounded drain — a stuck stream/executor must not wedge the whole process on SIGTERM.
        // 5s is already generous: a healthy connection drains in milliseconds.
        constexpr auto DRAIN_TIMEOUT = std::chrono::seconds{5};
        const auto DEADLINE = std::chrono::steady_clock::now() + DRAIN_TIMEOUT;
        while (!is_idle()) {
            if (std::chrono::steady_clock::now() >= DEADLINE) {
                std::size_t live_flows = 0;
                for (const auto& flow: m_flows) {
                    if (!flow->is_idle()) {
                        ++live_flows;
                    }
                }
                m_telemetry.warning(
                    "http2/server",
                    "close() timed out: {} flow(s) still live, executor idle={}",
                    live_flows,
                    m_executor.has_value() && m_executor->is_idle()
                );
                m_telemetry.event(
                    "http2.server.close_timeout",
                    {{"live_flows", std::to_string(live_flows)}}
                );
                return;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(20));
        }
    }

    /**
     * @brief GOAWAYs every in-progress session and tears each transport down, best effort.
     * @note A throwing session close is logged and skipped, never stops the rest.
     */
    void mark_closed() noexcept
    {
        for (auto& flow: m_flows) {
            try {
                flow->close();
            } catch (...) { // NOLINT(bugprone-empty-catch) — one bad session's teardown must
                            // not stop the rest from closing, or crash the shutdown path.
                m_telemetry.error("http2/server", "session close failed during shutdown");
                m_telemetry.event("http2.server.session_close_failed");
            }
        }
    }

    /**
     * @brief Whether every connection has drained and the executor has no pending work.
     * @return true if all flows and the executor are idle.
     */
    [[nodiscard]] bool is_idle() noexcept
    {
        if (m_executor.has_value() && !m_executor->is_idle()) {
            return false;
        }
        for (auto& flow: m_flows) {
            if (!flow->is_idle()) {
                return false;
            }
        }
        return true;
    }

private:
    telemetry::TelemetryRef m_telemetry;
    HttpExtensionRegistry m_extension_registry;
    std::vector<std::unique_ptr<ServerFlow>> m_flows;
    interfaces::io::ReceiveDispatchFn m_dispatch;
    std::optional<router::RouteHandler<>> m_server;
    std::optional<router::RouterExecutor> m_executor;
};

} // namespace io::layer::http2

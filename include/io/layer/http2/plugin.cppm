export module io_layer_http2:plugin;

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

class Client final : public interfaces::IClient
{
public:
    /**
     * @brief Builds an HTTP/2 client; the `ClientFlow` only appears when `on_connect()` fires.
     * @param dispatch forwarded into `ClientFlow` on connect.
     */
    explicit Client(
        interfaces::io::ReceiveDispatchFn&& dispatch,
        telemetry::TelemetryRef telemetry = {}
    ) :
        m_telemetry{telemetry},
        m_flow{nullptr},
        m_dispatch{std::move(dispatch)}
    {
    }

    /**
     * @brief Registers an extension into this client's registry.
     * @note Register before `on_connect()` builds the flow, or the extension misses the hooks.
     * @param extension the extension to register; null is a no-op.
     */
    void register_extension(std::shared_ptr<IHttpExtension> extension)
    {
        m_extension_registry.add_extension(std::move(extension));
    }

    /**
     * @brief Defaulted: `m_flow` is a `unique_ptr` and cleans itself up.
     */
    ~Client() override = default;

    /**
     * @brief Deleted: copying would double-own the flow and dispatch state.
     */
    Client(const Client&) = delete;
    /**
     * @brief Deleted, same reasoning as the copy ctor.
     */
    Client& operator=(const Client&) = delete;

    /**
     * @brief Deleted: moving isn't wired up here even though `IClient` allows it.
     */
    Client(Client&&) = delete;
    /**
     * @brief Deleted, matching the move ctor.
     */
    Client& operator=(Client&&) = delete;

    /**
     * @brief Spins up the `ClientFlow` and runs its handshake, returning the read callback.
     * @param send callback the flow uses to push bytes out.
     * @param close callback the flow uses to tear the connection down.
     * @return the read callback to invoke for every subsequent inbound chunk.
     */
    [[nodiscard]] ::shared::ReadCallback
    on_connect(::shared::SendCallback send, ::shared::CloseCallback close) override
    {
        // Flow only gets built once we actually have send/close callbacks to wire it up with.
        m_flow = std::make_unique<ClientFlow>(
            std::move(send),
            std::move(close),
            m_extension_registry,
            m_dispatch,
            m_telemetry
        );

        // on_connect() hands back a callback that itself runs the handshake and returns the
        // steady-state read callback — invoke it right away, no lazy deferral here.
        auto connector = m_flow->on_connect();

        return connector();
    }

    /**
     * @brief Forwards `req` into the flow's sender after downcasting to `HttpRequest`.
     * @warning A non-`HttpRequest` throws `std::bad_cast`; caught, logged, then dropped.
     * @note Before `on_connect()` this returns 0 and logs — `m_flow` isn't built yet.
     * @param req the request to send; must really be an `HttpRequest` at runtime.
     * @return the assigned stream id, or 0 on a cast failure or missing flow.
     */
    // Please pass in a HttpRequest object. Else this function will throw a std::bad_cast exception.
    std::uint32_t send(interfaces::io::IRequest& req) override
    {
        if (!m_flow) {
            m_telemetry.error("http2", "send() called before the connection was established");
            m_telemetry.event("http2.send.not_connected");
            return 0;
        }
        try {
            // Downcast to the concrete request type this protocol actually knows how to frame.
            auto& http_request = dynamic_cast<HttpRequest&>(req);

            return m_flow->sender(http_request);
        } catch (const std::bad_cast& e) {
            // Wrong IRequest type got routed here, no cap — log it and drop the request instead
            // of propagating the exception up to the caller.
            m_telemetry.error("http2", "Failed to cast IRequest to HttpRequest: {}", e.what());
            m_telemetry.event("http2.request.cast_failed", {{"error", e.what()}});
            return 0;
        }
    }

    /**
     * @brief Builds a fresh `HttpRequest` tagged with `stream_id`.
     * @param stream_id the stream id to tag the new request with.
     * @return a heap-allocated `HttpRequest`.
     */
    [[nodiscard]] std::unique_ptr<interfaces::io::IRequest>
    create_request(std::uint32_t stream_id) override
    {
        return std::make_unique<HttpRequest>(stream_id);
    }

    /**
     * @brief Opens the outbound TCP/TLS connection and drives `on_connect()` when it lands.
     * @warning `connect()` is async; `send()` is only safe after `on_connected` fires.
     * @param endpoint the peer endpoint to connect to.
     * @param leverager the io_uring leverager backing the connection.
     * @param contract_group the contract group the connector and worker register against.
     * @param verify_peer false to skip peer cert verification (self-signed dev certs).
     * @param on_connected fires once connect and handshake actually land.
     * @return success, or an error if a flow is already up or the connect fails.
     */
    [[nodiscard]] std::expected<void, std::string> connect(
        io::base::socket::Endpoint endpoint,
        io::base::leverage::Leverager<io::base::leverage::Context>& leverager,
        contract::ContractGroup<>& contract_group,
        bool verify_peer = true,
        std::function<void()> on_connected = {}
    )
    {
        if (m_socket_flow.has_value()) {
            return std::unexpected("client already running");
        }
        m_socket_flow
            .emplace(std::move(endpoint), leverager, contract_group, verify_peer, m_telemetry);
        m_socket_flow->add_on_accept(
            [this, on_connected = std::move(on_connected)](
                ::shared::SendCallback send,
                ::shared::CloseCallback close
            ) -> ::shared::ReadCallback
            {
                auto read_callback = on_connect(std::move(send), std::move(close));
                if (on_connected) {
                    on_connected();
                }
                return read_callback;
            }
        );
        return m_socket_flow->build();
    }

    /**
     * @brief Retries the connect/handshake sequence on the flow built by `connect()`.
     * @return success, or an error if not connecting or a fresh attempt fails.
     */
    std::expected<void, std::string> retry()
    {
        if (!m_socket_flow.has_value()) {
            return std::unexpected("client not connecting");
        }
        return m_socket_flow->retry();
    }

private:
    telemetry::TelemetryRef m_telemetry;
    std::unique_ptr<ClientFlow> m_flow;
    interfaces::io::ReceiveDispatchFn m_dispatch;
    HttpExtensionRegistry m_extension_registry;
    std::optional<io::base::flow::sync::
                      ClientFlowSocket<contract::ContractGroup<>, io::base::socket::Protocol::TLS>>
        m_socket_flow;
};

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

// HTTP/2 protocol implementation.
// Handles per-connection ServerFlow creation and request dispatch.
// Transport binding (socket, thread pool) is owned by the plugin (http2.cc).
class Http2Protocol final : public interfaces::IProtocol<Server>
{
public:
    /**
     * @brief Reads host/cert/key/port from `cfg`; every one of them is mandatory.
     * @warning The `= nullptr` default is a trap: passing it throws immediately.
     * @param cfg the plugin config to read `host`/`cert`/`key`/`port` from.
     * @throws std::runtime_error if `cfg` is null or any required field is missing/empty.
     */
    explicit Http2Protocol(
        const config::PluginConfig* cfg = nullptr,
        telemetry::TelemetryRef telemetry = {}
    ) :
        m_telemetry{telemetry}
    {
        // Guard — the "optional-looking" default param is a trap, nullptr always throws.
        if (cfg == nullptr) {
            throw std::runtime_error("config is required");
        }

        // Small local lookup helper — empty string_view stands in for "field not present".
        auto field = [&](std::string_view key) -> std::string_view
        {
            auto it = cfg->get_fields().find(std::string{key});
            return it != cfg->get_fields().end() ? std::string_view{it->second}
                                                 : std::string_view{};
        };

        // Every one of these five fields is mandatory — bail the moment one's missing, no
        // fallback defaults.
        auto host = field("host");
        if (host.empty()) {
            throw std::runtime_error("host is required");
        }
        auto cert = field("cert");
        if (cert.empty()) {
            throw std::runtime_error("cert is required");
        }
        auto key = field("key");
        if (key.empty()) {
            throw std::runtime_error("key is required");
        }
        auto port = field("port");
        if (port.empty()) {
            throw std::runtime_error("port is required");
        }

        // All fields validated non-empty — safe to store/parse into the real member types now.
        m_host = std::string{host};
        m_cert = std::string{cert};
        m_key = std::string{key};
        std::from_chars(port.data(), port.data() + port.size(), m_port);
    }

    /**
     * @brief This protocol's name.
     * @return always `"http/2"`.
     */
    [[nodiscard]] std::string_view get_protocol_name() const noexcept override
    {
        return "http/2";
    }

    /**
     * @brief The configured bind host.
     * @return the bind host, parsed from config in the ctor.
     */
    [[nodiscard]] std::string_view get_bind_host() const noexcept override
    {
        return m_host;
    }

    /**
     * @brief The configured bind port.
     * @return the bind port, parsed from config in the ctor.
     */
    [[nodiscard]] std::uint16_t get_bind_port() const noexcept override
    {
        return m_port;
    }

    /**
     * @brief The configured TLS cert path.
     * @return the TLS cert path, read from config in the ctor.
     */
    [[nodiscard]] std::string_view get_tls_cert() const noexcept override
    {
        return m_cert;
    }

    /**
     * @brief The configured TLS key path.
     * @return the TLS key path, read from config in the ctor.
     */
    [[nodiscard]] std::string_view get_tls_key() const noexcept override
    {
        return m_key;
    }

    /**
     * @brief Replaces the base's throw-by-default with a real implementation.
     * @return a heap-allocated, not-yet-built `Server`.
     */
    [[nodiscard]] std::unique_ptr<Server> get_server() override
    {
        return std::make_unique<Server>(m_telemetry);
    }

    /**
     * @brief Replaces the base's throw-by-default with a real implementation.
     * @note The `// TODO: implement client` above the signature is stale; this is no stub.
     * @param dispatch forwarded into the new `Client`'s ctor.
     * @return a heap-allocated `Client`, not yet connected.
     */
    // TODO: implement client
    [[nodiscard]] std::unique_ptr<interfaces::IClient>
    get_client(interfaces::io::ReceiveDispatchFn&& dispatch) override
    {
        return std::make_unique<Client>(std::move(dispatch), m_telemetry);
    }

private:
    std::string m_host = "localhost";
    std::uint16_t m_port = 8'080;
    std::string m_cert = "server.crt";
    std::string m_key = "server.key";
    telemetry::TelemetryRef m_telemetry;
};

} // namespace io::layer::http2

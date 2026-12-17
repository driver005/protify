export module io_layer_http2:client;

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

} // namespace io::layer::http2

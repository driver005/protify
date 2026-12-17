export module io_layer_http2:http2_protocol;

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


export import :client;
export import :server;

export namespace io::layer::http2 {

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

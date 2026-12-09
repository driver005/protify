export module io_layer_http2:extension;

import std;
import interfaces;
import :settings;

export namespace io::layer::http2 {

/**
 * @brief Extra behaviour bolted onto `Session`, driven by virtual hooks on each operation.
 * @note Hooks observe or mutate a reference; no hook writes frames or owns a stream.
 */
class IHttpExtension
{
public:
    /**
     * @brief Virtual dtor so concrete extensions clean up through the base pointer.
     */
    virtual ~IHttpExtension() = default;
    IHttpExtension() = default;
    IHttpExtension(const IHttpExtension&) = delete;
    IHttpExtension& operator=(const IHttpExtension&) = delete;
    IHttpExtension(IHttpExtension&&) = delete;
    IHttpExtension& operator=(IHttpExtension&&) = delete;

    /**
     * @brief This extension's self-identifying name (e.g. "websocket", "grpc").
     * @return the extension's name.
     */
    [[nodiscard]] virtual std::string_view name() const noexcept = 0;

    // ── Connection ──────────────────────────────────────────────────────────

    /**
     * @brief A new connection/session just opened.
     */
    virtual void on_connection_open() {}

    /**
     * @brief The connection is being torn down (GOAWAY sent or transport closed).
     * @param error_code the RFC 9113 error code the connection closed with.
     */
    virtual void on_connection_close(std::uint32_t error_code) {}

    /**
     * @brief A PING frame was received.
     * @param is_ack true if it was a PING ACK, false if the peer is pinging us.
     */
    virtual void on_ping(bool is_ack) {}

    /**
     * @brief A WINDOW_UPDATE frame was received.
     * @param stream_id the stream it applied to, or 0 for a connection-level window update.
     * @param increment the flow-control window increment.
     */
    virtual void on_window_update(std::uint32_t stream_id, std::uint32_t increment) {}

    /**
     * @brief Our own SETTINGS were acknowledged by the peer (SETTINGS ACK received).
     */
    virtual void on_settings_ack() {}

    /**
     * @brief The local SETTINGS are about to be sent; mutate `local` to add vendor ids.
     * @param local the outgoing local settings to (optionally) mutate before serialization.
     */
    virtual void on_local_settings(Settings& local) {}

    /**
     * @brief The peer's SETTINGS were received and applied; vendor ids visible here.
     * @param remote the peer's just-applied settings.
     */
    virtual void on_remote_settings(const Settings& remote) {}

    // ── Stream lifecycle ────────────────────────────────────────────────────

    /**
     * @brief A new stream was created.
     * @param stream_id the new stream's id.
     */
    virtual void on_stream_open(std::uint32_t stream_id) {}

    /**
     * @brief The peer reset a stream (RST_STREAM received).
     * @param stream_id the reset stream's id.
     * @param error_code the RFC 9113 error code the peer reported.
     */
    virtual void on_stream_reset(std::uint32_t stream_id, std::uint32_t error_code) {}

    /**
     * @brief A stream reached its graceful teardown (closed / tombstoned).
     * @param stream_id the closed stream's id.
     */
    virtual void on_stream_close(std::uint32_t stream_id) {}

    // ── Headers / requests / responses (delivered decoded) ──────────────────

    /**
     * @brief One decoded header field arrived on a stream's request/trailers.
     * @note Fields arrive post-HPACK; the codec is shared stateful, so nobody decodes raw bytes.
     * @param stream_id the stream the field belongs to.
     * @param name the header field name.
     * @param value the header field value.
     */
    virtual void
    on_header_added(std::uint32_t stream_id, std::string_view name, std::string_view value)
    {
    }

    /**
     * @brief A HEADERS block finished decoding into a request (client responses land here too).
     * @param stream_id the stream the request arrived on.
     * @param request the decoded request.
     */
    virtual void on_request_incoming(std::uint32_t stream_id, interfaces::io::IRequest& request) {}

    /**
     * @brief A request is about to be framed and sent out (client side).
     * @param stream_id the stream the request is going out on.
     * @param request the request being sent (may be mutated before framing).
     */
    virtual void on_request_outgoing(std::uint32_t stream_id, interfaces::io::IRequest& request) {}

    /**
     * @brief A response is about to be framed and sent out (server side).
     * @param stream_id the stream the response is going out on.
     * @param response the response being sent (may be mutated before framing).
     */
    virtual void on_response_outgoing(std::uint32_t stream_id, interfaces::io::IResponse& response)
    {
    }

    /**
     * @brief A stream's trailers (a second HEADERS block after DATA) finished decoding.
     * @param stream_id the stream the trailers arrived on.
     * @param trailers the decoded trailer fields.
     */
    virtual void on_trailers(std::uint32_t stream_id, interfaces::io::IRequest& trailers) {}

    // ── Raw frames ──────────────────────────────────────────────────────────

    /**
     * @brief A frame the core doesn't decode into headers finished being read (DATA or unknown).
     * @warning `payload` only lives for the duration of this call — copy it or lose it.
     * @param stream_id the stream the frame arrived on (0 for connection-level).
     * @param type the raw wire frame-type byte.
     * @param flags the frame's flag byte.
     * @param payload the raw frame payload, valid only during this call.
     * @param end_stream true if the frame carried END_STREAM.
     */
    virtual void on_frame_complete(
        std::uint32_t stream_id,
        std::uint8_t type,
        std::uint8_t flags,
        std::span<const std::byte> payload,
        bool end_stream
    )
    {
    }
};

/**
 * @brief Holds every registered `IHttpExtension` for one process: a fan-out box with no opinions.
 * @note No dispatch logic here; callers iterate. An empty registry makes fan-out a no-op.
 */
class HttpExtensionRegistry
{
public:
    /**
     * @brief Registers an extension so it starts receiving hook calls.
     * @note No-op if `extension` is null. There is no unregister.
     * @param extension the extension instance to add.
     */
    void add_extension(std::shared_ptr<IHttpExtension> extension)
    {
        if (extension) {
            m_extensions.push_back(std::move(extension));
        }
    }

    /**
     * @brief Whether any extension is registered.
     * @return true if at least one extension is registered.
     */
    [[nodiscard]] bool has_extensions() const noexcept
    {
        return !m_extensions.empty();
    }

    /**
     * @brief Every registered extension, in registration order.
     * @return the registered extensions.
     */
    [[nodiscard]] const std::vector<std::shared_ptr<IHttpExtension>>&
    get_extensions() const noexcept
    {
        return m_extensions;
    }

    /**
     * @brief Runs `fn` on every extension, in registration order; zero iterations if none.
     * @tparam Fn a callable taking the registered `std::shared_ptr<IHttpExtension>` (by ref).
     * @param fn the functor to run against each extension.
     */
    template<typename Fn>
    void for_each(Fn&& fn) const
    {
        for (const auto& extension: m_extensions) {
            fn(extension);
        }
    }

private:
    std::vector<std::shared_ptr<IHttpExtension>> m_extensions;
};

} // namespace io::layer::http2

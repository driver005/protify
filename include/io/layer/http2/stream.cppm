module;
// TODO: Remove if std module is fixed i can not switch to libc++ for now so this is really killing
// me
#include <ranges>

export module io_layer_http2:stream;

import std;
import io_types;
import error;
import io_base_compressions;
import telemetry;
import interfaces;
import io_buffering;
import :extension;
import :settings;
import :frame;
import :helper;
import :consts;
import :request;
import :response;

template<typename T, typename... Args>
static constexpr T make_conditional(Args&&... args)
{
    // monostate means "nothing to build" — every other T actually gets constructed from args.
    if constexpr (std::is_same_v<T, std::monostate>) {
        return {};
    } else {
        return T{std::forward<Args>(args)...};
    }
}

export namespace io::layer::http2 {

template<bool IsStreamBased = true>
class Stream;

class ConnectionLevelHelper
{
public:
    /**
     * @brief Builds the connection-level helper state, tracking the GOAWAY error code to report.
     * @param connection_error_code the error code to report on GOAWAY; defaults to a clean one.
     */
    ConnectionLevelHelper(
        error::http::Http2ErrorCode connection_error_code =
            error::http::Http2ErrorCode::NO_ERROR_CODE
    ) :
        m_connection_error_code{connection_error_code}
    {
    }

    /**
     * @brief Sets the error code to report if this connection sends GOAWAY.
     * @param error_code the error code to store.
     */
    void set_connection_error_code(error::http::Http2ErrorCode error_code) noexcept
    {
        m_connection_error_code = error_code;
    }

    /**
     * @brief The currently tracked connection error code.
     * @return the error code that will be reported on GOAWAY.
     */
    [[nodiscard]] const error::http::Http2ErrorCode& get_connection_error_code() const noexcept
    {
        return m_connection_error_code;
    }

private:
    error::http::Http2ErrorCode m_connection_error_code;
};

class StreamLevelHelper
{
public:
    /**
     * @brief Builds per-stream state: request/response pair, HPACK codec, header block buffer.
     * @param STREAM_ID the stream this helper belongs to.
     * @param connection_stream shared connection-level stream for bubbling window accounting.
     * @param decoding_table the shared HPACK dynamic table for decoding incoming headers.
     * @param encoding_table the shared HPACK dynamic table for encoding outgoing headers.
     * @param is_server true if inbound HEADERS decode into the request, false into the response.
     */
    StreamLevelHelper(
        const std::uint32_t STREAM_ID,
        Stream<false>& connection_stream,
        std::reference_wrapper<codec::hpack::HPackTable> decoding_table,
        std::reference_wrapper<codec::hpack::HPackTable> encoding_table,
        bool is_server
    ) :
        m_connection_stream{connection_stream},
        m_request{STREAM_ID},
        m_response{STREAM_ID},
        m_is_server{is_server},
        m_hpack{
            decoding_table,
            encoding_table,
            m_request,
            m_response,
            // Server: inbound HEADERS are a request; client: they're the response.
            is_server,
        },
        m_header_block{std::make_optional<::io::buffering::BufferView>()}
    {
    }

    // TODO: check if (STREAM_ID % 2 == 0); is true?

    /**
     * @brief The body inbound DATA belongs on: request body on a server, response body on a client.
     * @return mutable buffer view for the role-appropriate incoming body.
     */
    [[nodiscard]] ::io::buffering::BufferView& get_incoming_body() noexcept
    {
        return m_is_server ? m_request.get_body() : m_response.get_body();
    }

    /**
     * @brief Flags whether this stream is mid-block, still awaiting trailing CONTINUATION frames.
     * @param value true if more CONTINUATION frames are still expected.
     */
    void set_expecting_continuation(bool value) noexcept
    {
        m_expecting_continuation = value;
    }

    /**
     * @brief Flags whether the remote side is fully done sending on this stream.
     * @param value true once the remote side has sent END_STREAM.
     */
    void set_remote_done(bool value) noexcept
    {
        m_remote_done = value;
    }

    /**
     * @brief Drops the header block buffer, so a later `get_header_block()` throws.
     */
    void clear_header_block() noexcept
    {
        m_header_block.reset();
    }

    /**
     * @brief The pending header block buffer, accumulating HEADERS/CONTINUATION payload bytes.
     * @warning One HEADERS collection per stream; a second try is a PROTOCOL_ERROR.
     * @return the live header block buffer.
     * @throws error::http::ConnectionError if the block was already cleared.
     */
    ::io::buffering::BufferView& get_header_block()
    {
        // Guard — a cleared header block means headers were already fully collected once on
        // this stream; HTTP/2 doesn't allow a second collection, that's a straight L for whoever
        // tries it.
        if (!m_header_block.has_value()) {
            throw error::http::ConnectionError(
                error::http::Http2ErrorCode::PROTOCOL_ERROR,
                "You are trying to receive second collection of headers on the same stream ID `{}`",
                m_request.get_stream_id()
            );
        }
        return m_header_block.value();
    }

    /**
     * @brief Where this HEADERS block's bytes go: primary block, or the separate trailer buffer.
     * @return the live buffer HEADERS/CONTINUATION payload bytes should accumulate into.
     * @throws error::http::ConnectionError via `get_header_block()` in the empty-primary case.
     */
    ::io::buffering::BufferView& get_header_block_for_write()
    {
        if (m_primary_headers_done) {
            if (!m_trailer_block.has_value()) {
                m_trailer_block = std::make_optional<::io::buffering::BufferView>();
            }
            return m_trailer_block.value();
        }
        return get_header_block();
    }

    /**
     * @brief Drops the trailer block buffer, marking it consumed.
     */
    void clear_trailer_block() noexcept
    {
        m_trailer_block.reset();
    }

    /**
     * @brief Marks the primary HEADERS block decoded, so the next HEADERS block is trailers.
     */
    void mark_primary_headers_done() noexcept
    {
        m_primary_headers_done = true;
    }

    /**
     * @brief Whether the primary HEADERS block has already been decoded.
     * @return true once `mark_primary_headers_done()` has run.
     */
    [[nodiscard]] bool primary_headers_done() const noexcept
    {
        return m_primary_headers_done;
    }

    /**
     * @brief The shared connection-level stream this stream's window accounting bubbles into.
     * @return a reference wrapper to the connection-level stream.
     */
    std::reference_wrapper<Stream<false>> get_connection_stream() noexcept
    {
        return m_connection_stream;
    }

    /**
     * @brief Mutable access to this stream's request.
     * @return the request.
     */
    HttpRequest& get_request() noexcept
    {
        return m_request;
    }

    /**
     * @brief Mutable access to this stream's response.
     * @return the response.
     */
    HttpResponse& get_response() noexcept
    {
        return m_response;
    }

    /**
     * @brief Mutable access to this stream's HPACK codec.
     * @return the HPACK codec.
     */
    codec::hpack::Hpack<>& get_hpack() noexcept
    {
        return m_hpack;
    }

    /**
     * @brief Whether this stream is still waiting on trailing CONTINUATION frames.
     * @return true if more CONTINUATION frames are expected.
     */
    [[nodiscard]] bool get_expecting_continuation() const noexcept
    {
        return m_expecting_continuation;
    }

    /**
     * @brief Whether the remote side has finished sending on this stream.
     * @return true if END_STREAM has already been received.
     */
    [[nodiscard]] bool get_is_remote_done() const noexcept
    {
        return m_remote_done;
    }

private:
    std::reference_wrapper<Stream<false>> m_connection_stream;
    HttpRequest m_request;
    HttpResponse m_response;
    bool m_is_server{true};
    codec::hpack::Hpack<> m_hpack;
    std::optional<::io::buffering::BufferView> m_header_block;
    std::optional<::io::buffering::BufferView> m_trailer_block;
    bool m_expecting_continuation{false};
    bool m_remote_done{false};
    bool m_primary_headers_done{false};
};

template<bool IsStreamBased = true>
class Stream
{
public:
    /**
     * @brief Builds the stream id 0 instance that owns connection-scoped frames.
     * @note Only enabled for `!IsStreamBased`; windows seed from the remote initial window.
     * @param local_settings reference to the session's local settings.
     * @param remote_settings reference to the session's remote settings.
     */
    Stream(
        std::reference_wrapper<Settings> local_settings,
        std::reference_wrapper<Settings> remote_settings,
        telemetry::Telemetry& telemetry
    )
        requires(!IsStreamBased)
        :
        m_telemetry{&telemetry},
        m_state_machine{StreamStateMachine{0}},
        m_send_window{static_cast<std::int32_t>(remote_settings.get().get_initial_window_size())},
        m_recv_window{static_cast<std::int32_t>(remote_settings.get().get_initial_window_size())},
        m_local_settings{local_settings},
        m_remote_settings{remote_settings},
        m_stream_helper{ConnectionLevelHelper{error::http::Http2ErrorCode::NO_ERROR_CODE}}
    {
    }

    /**
     * @brief Builds a per-request stream for `STREAM_ID`, validating id parity up front.
     * @note Only enabled for `IsStreamBased`; client streams are odd, servers push even ids.
     * @warning Parity errors differ: bad client id PROTOCOL_ERROR, bad server id INTERNAL_ERROR.
     * @param STREAM_ID the stream id this instance represents.
     * @param connection_stream reference to the shared connection-level stream.
     * @param decoding_table the shared HPACK dynamic table for decoding.
     * @param encoding_table the shared HPACK dynamic table for encoding.
     * @param local_settings reference to the session's local settings.
     * @param remote_settings reference to the session's remote settings.
     * @param is_client_initiated true to validate `STREAM_ID` as odd (client), false as even.
     * @param is_server true if inbound HEADERS decode into the request.
     * @throws error::http::ConnectionError if `STREAM_ID`'s parity doesn't match.
     */
    Stream(
        const std::uint32_t STREAM_ID,
        Stream<false>& connection_stream,
        std::reference_wrapper<codec::hpack::HPackTable> decoding_table,
        std::reference_wrapper<codec::hpack::HPackTable> encoding_table,
        std::reference_wrapper<Settings> local_settings,
        std::reference_wrapper<Settings> remote_settings,
        telemetry::Telemetry& telemetry,
        bool is_client_initiated = true,
        bool is_server = true
    )
        requires IsStreamBased
        :
        m_telemetry{&telemetry},
        m_state_machine{StreamStateMachine{STREAM_ID}},
        m_send_window{static_cast<std::int32_t>(remote_settings.get().get_initial_window_size())},
        m_recv_window{static_cast<std::int32_t>(remote_settings.get().get_initial_window_size())},
        m_local_settings{local_settings},
        m_remote_settings{remote_settings},
        m_stream_helper{StreamLevelHelper{
            STREAM_ID,
            connection_stream,
            decoding_table,
            encoding_table,
            is_server
        }}
    {
        if (is_client_initiated) {
            // As a server, frames we receive from a client MUST be odd if non-zero
            if (STREAM_ID > 0 && (STREAM_ID % 2 == 0)) {
                throw error::http::ConnectionError(
                    error::http::Http2ErrorCode::PROTOCOL_ERROR,
                    "Client-initiated stream ID must be odd"
                );
            }
        } else {
            // Server-initiated (pushed) streams are always even — different error code than
            // the client-parity check above, not symmetric on purpose per the class docs.
            if (STREAM_ID % 2 != 0) {
                throw error::http::ConnectionError(
                    error::http::Http2ErrorCode::INTERNAL_ERROR,
                    "Server-initiated stream ID must be even"
                );
            }
        }
    }

    /**
     * @brief Runs `cleanup_resources()` on the way out.
     */
    ~Stream()
    {
        cleanup_resources();
    }

    Stream(const Stream&) = default;
    Stream& operator=(const Stream&) = default;
    Stream(Stream&&) = default;
    Stream& operator=(Stream&&) = default;

    /**
     * @brief Connection-level receiver: WINDOW_UPDATE, GOAWAY, PING, SETTINGS only.
     * @note Only enabled for `!IsStreamBased`; the stream overload covers the other role.
     * @warning PRIORITY throws unconditionally — this implementation never supported it.
     * @tparam Role the sender/receiver role tag on the incoming `FrameHeader`.
     * @param header the already-parsed frame header.
     * @param reader the reader at the payload; consumed by exactly `header.get_length()` bytes.
     * @param extension_registry receives window/ping/frame hooks.
     * @return a reply frame (SETTINGS ACK, PING ACK, echoed GOAWAY), or `std::nullopt`.
     * @throws error::http::ConnectionError for PRIORITY or any stream-scoped frame type here.
     */
    template<types::FrameRole Role>
        requires(!IsStreamBased)
    std::optional<FrameBuilder<types::FrameRole::SENDER>> receive(
        const FrameHeader<Role>& header,
        ::io::buffering::BufferReader& reader,
        HttpExtensionRegistry& extension_registry
    )
    {
        const auto& type = header.get_type();
        std::optional<FrameBuilder<types::FrameRole::SENDER>> response = std::nullopt;

        m_telemetry->debug(
            "http2/conn",
            "frame {} len={} flags={}",
            type,
            header.get_length(),
            header.get_flags()
        );

        // Fan out on frame type — only connection-scoped types are legal here.
        switch (type) {
            case types::FrameType::WINDOW_UPDATE:
                {
                    // Connection-level window update — bumps our send window, no reply needed.
                    auto increment = reader | ReadWindowIncrementAdaptor{};

                    m_telemetry->debug("http2/conn", "WINDOW_UPDATE increment={}", increment);

                    update_send_window(increment);

                    extension_registry.for_each(
                        [&](auto& extension)
                        {
                            extension->on_window_update(0, increment);
                        }
                    );
                    break;
                }
            case types::FrameType::GOAWAY:
                {
                    // Peer's telling us to wind down — record their last-stream threshold and echo
                    // our own GOAWAY back with whatever error code we're currently tracking.
                    m_telemetry->debug(
                        "http2/conn",
                        "GOAWAY last_stream={} code={}",
                        header.get_stream_id(),
                        m_stream_helper.get_connection_error_code()
                    );

                    m_remote_settings.get().set_last_stream_id(header.get_stream_id());

                    auto payload =
                        std::views::empty<std::byte> |
                        io::shared_codec::endian::WriteBigEndianAdaptor<std::uint32_t>{
                            header.get_stream_id()
                        } |
                        io::shared_codec::endian::WriteBigEndianAdaptor<std::uint32_t>{
                            std::to_underlying(m_stream_helper.get_connection_error_code())
                        };

                    response = FrameBuilder<types::FrameRole::SENDER>{*m_telemetry}
                                   .add_type(types::FrameType::GOAWAY)
                                   .add_flags(0)
                                   .add_stream_id(0)
                                   .add_payload(payload)
                                   .build();
                    break;
                }

            case types::FrameType::PING:
                {
                    m_telemetry->debug("http2/conn", "PING flags={}", header.get_flags());

                    const auto& flags = header.get_flags();

                    // ACK — a reply to a PING we sent earlier, feed it to the round-trip tracker.
                    // Non-ACK — peer's pinging us, echo the same 8 bytes back with ACK set.
                    if (flags & types::Flags::ACK) {
                        auto payload_array = reader | std::views::take(8) |
                                             std::ranges::to<std::vector<std::byte>>();
                        if (!m_remote_settings.get().get_ping_tracker().on_ack(payload_array)) {
                            m_telemetry->warning("http2/conn", "unsolicited PING ACK, ignoring");
                            m_telemetry->event("http2.stream.unsolicited_ping_ack");
                        }
                    } else {
                        m_remote_settings.get().get_ping_tracker().note_activity();

                        m_telemetry->debug("http2/conn", "PING sending ACK");

                        response = FrameBuilder<types::FrameRole::SENDER>{*m_telemetry}
                                       .add_type(types::FrameType::PING)
                                       .add_flags(types::Flags::ACK)
                                       .add_stream_id(0)
                                       .add_payload(reader | std::views::take(8))
                                       .build();
                    }

                    extension_registry.for_each(
                        [&](auto& extension)
                        {
                            extension->on_ping((flags & types::Flags::ACK) != 0);
                        }
                    );
                    break;
                }

            case types::FrameType::SETTINGS:
                {
                    // Delegate the whole SETTINGS dance (ACK short-circuit, decode, window delta,
                    // reply ACK) to the dedicated helper.
                    response = handle_settings(header, reader, extension_registry);
                    break;
                }
            case types::FrameType::PRIORITY:
                {
                    // Deprecated frame type, unconditionally rejected — this implementation never
                    // supported it.
                    throw error::http::ConnectionError(
                        error::http::Http2ErrorCode::PROTOCOL_ERROR,
                        "PRIORITY frames are not supported in this implementation - deprecated "
                        "in HTTP/2 (RFC9113)"
                    );
                }

            case types::FrameType::DATA:
            case types::FrameType::HEADERS:
            case types::FrameType::PUSH_PROMISE:
            case types::FrameType::CONTINUATION:
            case types::FrameType::RST_STREAM:
                {
                    // Every one of these is inherently stream-scoped — none of them make sense on
                    // the connection-level (stream 0) receiver.
                    throw error::http::ConnectionError(
                        error::http::Http2ErrorCode::PROTOCOL_ERROR,
                        std::format("Type `{}` is not valid on connection-level stream", type)
                    );
                }
            default:
                {
                    // Not one of the 10 RFC 9113 types — per §4.1, unknown frame types MUST be
                    // ignored. Before discarding, hand the raw frame to every extension's
                    // on_frame_complete().
                    if (extension_registry.has_extensions()) {
                        ::io::buffering::BufferView view;
                        if (header.get_length() > 0) {
                            reader.grow_view(view, header.get_length());
                        }
                        auto payload = view | std::ranges::to<std::vector<std::byte>>();
                        bool end_stream = (header.get_flags() & types::Flags::END_STREAM) != 0;
                        extension_registry.for_each(
                            [&](auto& extension)
                            {
                                extension->on_frame_complete(
                                    get_stream_id(),
                                    std::to_underlying(type),
                                    header.get_flags(),
                                    payload,
                                    end_stream
                                );
                            }
                        );
                    }
                    break;
                }
        }

        // Whatever branch ran, the frame's payload bytes get consumed off the reader here.
        reader.consume(header.get_length());

        return response;
    }

    /**
     * @brief Stream-level receiver: the workhorse for per-request frames.
     * @note Only enabled for `IsStreamBased`; see the connection-level overload.
     * @warning Any non-CONTINUATION frame mid-block is an immediate PROTOCOL_ERROR (§6.10).
     * @warning PRIORITY, SETTINGS, PING, GOAWAY are all rejected here — connection-scoped only.
     * @tparam Role the sender/receiver role tag on the incoming `FrameHeader`.
     * @param header the already-parsed frame header.
     * @param reader the reader at the payload; consumed by exactly `header.get_length()` bytes.
     * @param extension_registry receives data/header/reset/window hooks.
     * @return a reply frame (currently only WINDOW_UPDATE top-ups), or `std::nullopt`.
     * @throws error::http::ConnectionError for illegal transitions, interleaving, bad frames.
     * @throws error::http::StreamError on RST_STREAM or a flow-control violation.
     */
    template<types::FrameRole Role>
        requires IsStreamBased
    std::optional<FrameBuilder<types::FrameRole::SENDER>> receive(
        const FrameHeader<Role>& header,
        ::io::buffering::BufferReader& reader,
        HttpExtensionRegistry& extension_registry
    )
    {
        const auto& type = header.get_type();

        // Reply frame this call wants sent back, if any (currently only WINDOW_UPDATE top-ups).
        std::optional<FrameBuilder<types::FrameRole::SENDER>> response;

        m_telemetry->debug(
            "http2/stream",
            "stream {} frame {} len={} flags={}",
            get_stream_id(),
            type,
            header.get_length(),
            header.get_flags()
        );

        // Guard — mid-HEADERS-block, only CONTINUATION frames are allowed to interleave.
        if (m_stream_helper.get_expecting_continuation() &&
            type != types::FrameType::CONTINUATION) {
            throw error::http::ConnectionError(
                error::http::Http2ErrorCode::PROTOCOL_ERROR,
                std::format("Stream expecting CONTINUATION but received `{}`", type),
                get_stream_id()
            );
        }

        // Run the frame through the state machine first — illegal transitions throw before any
        // payload data gets touched below.
        m_state_machine.advance(header.get_type(), header.get_flags(), false);

        switch (type) {
            case types::FrameType::DATA:
                {
                    // Debit both flow-control windows, then read the payload into the inbound
                    // body — request on a server, response on a client.
                    auto& view = m_stream_helper.get_incoming_body();
                    std::size_t size_before = view.size();
                    if (header.get_length() > 0) {
                        if (size_before + header.get_length() > MAX_REQUEST_BODY_BYTES) {
                            throw error::http::StreamError(
                                get_stream_id(),
                                error::http::Http2ErrorCode::ENHANCE_YOUR_CALM,
                                std::format(
                                    "Request body exceeds the {} byte cap",
                                    MAX_REQUEST_BODY_BYTES
                                )
                            );
                        }

                        consume_window(header.get_length(), false);

                        reader.grow_view(view, header.get_length());

                        // Top the stream window back up as data lands, otherwise the peer's
                        // send window drains to zero at ~64 KiB and uploads stall forever.
                        if (needs_recv_window_update()) {
                            if (const auto INCREMENT = recv_window_increment(); INCREMENT != 0) {
                                auto payload =
                                    std::views::empty<std::byte> |
                                    io::shared_codec::endian::WriteBigEndianAdaptor{INCREMENT} |
                                    std::ranges::to<std::vector<std::byte>>();

                                apply_recv_window(INCREMENT);
                                response = FrameBuilder<types::FrameRole::SENDER>{*m_telemetry}
                                               .add_type(types::FrameType::WINDOW_UPDATE)
                                               .add_flags(0)
                                               .add_stream_id(get_stream_id())
                                               .add_payload(payload)
                                               .build();
                            }
                        }
                        if (view.size() != size_before + header.get_length()) {
                            throw error::http::ConnectionError(
                                error::http::Http2ErrorCode::INTERNAL_ERROR,
                                std::format(
                                    "Failed to read DATA payload expected `{}`, got `{}` bytes",
                                    header.get_length(),
                                    view.size() - size_before
                                ),
                                get_stream_id()
                            );
                        }
                    }

                    const auto& flags = header.get_flags();
                    bool end_stream = (flags & types::Flags::END_STREAM) != 0;

                    // Hand this DATA frame's bytes to every extension. `size_before` isolates just
                    // this frame's tail from the accumulated body.
                    if (extension_registry.has_extensions()) {
                        auto payload = view | std::views::drop(size_before) |
                                       std::ranges::to<std::vector<std::byte>>();
                        extension_registry.for_each(
                            [&](auto& extension)
                            {
                                extension->on_frame_complete(
                                    get_stream_id(),
                                    std::to_underlying(types::FrameType::DATA),
                                    header.get_flags(),
                                    payload,
                                    end_stream
                                );
                            }
                        );
                    }

                    break;
                }

            case types::FrameType::HEADERS:
            case types::FrameType::PUSH_PROMISE:
            case types::FrameType::CONTINUATION:
                {
                    // All three feed the same accumulating header block buffer — trailers-aware, so
                    // a second HEADERS block (trailers) lands in a separate buffer instead of
                    // hitting the ordinary single-collection guard.
                    auto& view = m_stream_helper.get_header_block_for_write();
                    if (header.get_length() > 0) {
                        reader.grow_view(view, header.get_length());
                        if (view.size() != header.get_length()) {
                            throw error::http::ConnectionError(
                                error::http::Http2ErrorCode::INTERNAL_ERROR,
                                std::format(
                                    "Failed to read {} payload expected `{}`, got `{}` bytes",
                                    type,
                                    header.get_length(),
                                    view.size()
                                ),
                                get_stream_id()
                            );
                        }
                    }

                    // END_HEADERS closes the block out and triggers HPACK decode right away;
                    // otherwise flag that more CONTINUATION frames are still expected.
                    const auto& flags = header.get_flags();
                    if (flags & types::Flags::END_HEADERS) {
                        m_stream_helper.set_expecting_continuation(false);
                        handle_header(view, extension_registry);

                        m_telemetry->debug(
                            "http2/stream",
                            "stream {} {} {} bytes",
                            get_stream_id(),
                            type,
                            view.size()
                        );
                    } else {
                        m_stream_helper.set_expecting_continuation(true);

                        m_telemetry->debug(
                            "http2/stream",
                            "stream {} {} {} bytes (partial)",
                            get_stream_id(),
                            type,
                            view.size()
                        );
                    }

                    break;
                }

            case types::FrameType::WINDOW_UPDATE:
                {
                    // Peer's topping up how much we're allowed to send them.
                    auto increment = reader | ReadWindowIncrementAdaptor{};

                    m_telemetry->debug(
                        "http2/stream",
                        "stream {} WINDOW_UPDATE increment={}",
                        get_stream_id(),
                        increment
                    );

                    update_send_window(increment);

                    extension_registry.for_each(
                        [&](auto& extension)
                        {
                            extension->on_window_update(get_stream_id(), increment);
                        }
                    );
                    break;
                }

            case types::FrameType::RST_STREAM:
                {
                    // Peer's killing this stream, lowkey no warning — clean up immediately and
                    // surface it as a StreamError so the session can respond with a targeted
                    // teardown instead of a full GOAWAY.
                    auto error_code = reader | std::views::take(4) |
                                      io::shared_codec::endian::ReadBigEndianAdaptor<>{};

                    extension_registry.for_each(
                        [&](auto& extension)
                        {
                            extension->on_stream_reset(get_stream_id(), error_code);
                        }
                    );

                    cleanup_resources();

                    throw error::http::StreamError(
                        get_stream_id(),
                        error::http::Http2ErrorInfo::from_code(error_code),
                        "Stream reset via RST_STREAM frame"
                    );
                }

            case types::FrameType::PRIORITY:
                {
                    // Same deprecated-frame rejection as the connection-level receiver.
                    throw error::http::ConnectionError(
                        error::http::Http2ErrorCode::PROTOCOL_ERROR,
                        "PRIORITY frames are not supported in this implementation - deprecated "
                        "in HTTP/2 (RFC9113)"
                    );
                }

            case types::FrameType::SETTINGS:
                {
                    // Connection-scoped only — never valid on a real per-request stream.
                    throw error::http::ConnectionError(
                        error::http::Http2ErrorCode::PROTOCOL_ERROR,
                        "SETTINGS frame are not valid on stream-level stream and can only "
                        "be processed after the connection preface"
                    );
                }

            case types::FrameType::PING:
            case types::FrameType::GOAWAY:
                {
                    // Also connection-scoped only.
                    throw error::http::ConnectionError(
                        error::http::Http2ErrorCode::PROTOCOL_ERROR,
                        std::format("Type `{}` is not valid on stream-level stream", type)
                    );
                }

            default:
                {
                    // Not one of the 10 RFC 9113 types — per §4.1, unknown frame types MUST be
                    // ignored. Before discarding, hand the raw frame to every extension's
                    // on_frame_complete().
                    if (extension_registry.has_extensions()) {
                        ::io::buffering::BufferView view;
                        if (header.get_length() > 0) {
                            reader.grow_view(view, header.get_length());
                        }
                        auto payload = view | std::ranges::to<std::vector<std::byte>>();
                        bool end_stream = (header.get_flags() & types::Flags::END_STREAM) != 0;
                        extension_registry.for_each(
                            [&](auto& extension)
                            {
                                extension->on_frame_complete(
                                    get_stream_id(),
                                    std::to_underlying(type),
                                    header.get_flags(),
                                    payload,
                                    end_stream
                                );
                            }
                        );
                    }
                    break;
                }
        }

        // Consume the frame's payload bytes off the reader regardless of which branch ran.
        reader.consume(header.get_length());

        // Remote side just finished — flag it so Session::receive() knows to fire the response
        // dispatch. END_STREAM is the reliable signal here: from HALF_CLOSED_LOCAL (client sent
        // its request with END_STREAM) the peer's final DATA lands the stream in CLOSED, not
        // HALF_CLOSED_REMOTE, and a state check alone missed the response entirely.
        if ((header.get_flags() & types::Flags::END_STREAM) != 0 ||
            m_state_machine.get_state() == types::StreamState::HALF_CLOSED_REMOTE) {
            m_stream_helper.set_remote_done(true);
        }

        // Stream fully closed as a result of this frame — release its transient state.
        if (m_state_machine.is_closed()) {
            cleanup_resources();
            response.reset(); // nothing to top up on a dead stream
        }

        return response;
    }

    /**
     * @brief Decodes a completed header block into the request/response, then clears it.
     * @warning An empty `view` skips the clear, so a later second HEADERS block slips past.
     * @note A second HEADERS block is trailers, decoded into a throwaway request.
     * @param view the accumulated header block bytes to decode.
     * @param extension_registry the registry receiving the field/request/trailer hooks.
     * @throws error::http::StreamError if HPACK decoding fails or leaves bytes unconsumed.
     */
    void handle_header(::io::buffering::BufferView& view, HttpExtensionRegistry& extension_registry)
    {
        // Fire on_header_added() for every decoded field of `req` — visits the static/dynamic
        // HeaderEntry variant, resolving a static field's Token name back to its string.
        auto fire_headers = [&](interfaces::io::IRequest& req)
        {
            if (!extension_registry.has_extensions()) {
                return;
            }
            for (const auto& entry: req.get_headers()) {
                std::string_view header_name;
                std::string_view header_value;
                std::visit(
                    [&](const auto& field)
                    {
                        using NameType = std::decay_t<decltype(field->get_name())>;
                        if constexpr (std::is_same_v<NameType, interfaces::io::types::Token>) {
                            header_name =
                                interfaces::io::types::TokenCodec::to_string(field->get_name());
                        } else {
                            header_name = field->get_name();
                        }
                        header_value = field->get_value();
                    },
                    entry
                );
                extension_registry.for_each(
                    [&](auto& extension)
                    {
                        extension->on_header_added(get_stream_id(), header_name, header_value);
                    }
                );
            }
        };

        if (m_stream_helper.primary_headers_done()) {
            // Trailers — decode into a throwaway request instead of m_request, reusing the same
            // shared decoding table so HPACK dynamic-table state stays in sync with the peer.
            if (!view.empty()) {
                HttpRequest trailers{get_stream_id()};
                try {
                    if (auto consumed = m_stream_helper.get_hpack().decode_into(trailers, view);
                        consumed < view.size()) {
                        throw error::http::StreamError(
                            get_stream_id(),
                            error::http::Http2ErrorCode::COMPRESSION_ERROR,
                            std::format(
                                "HPACK decoding did not consume entire trailers payload: "
                                "consumed `{}` bytes but payload size is `{}` bytes",
                                consumed,
                                view.size()
                            )
                        );
                    }
                } catch (error::http::Http2Exception& e) {
                    m_stream_helper.clear_trailer_block();
                    throw error::http::StreamError(
                        get_stream_id(),
                        error::http::Http2ErrorCode::COMPRESSION_ERROR,
                        std::format("HPACK decoding error `{}`", e.what())
                    );
                } catch (std::out_of_range& e) {
                    m_stream_helper.clear_trailer_block();
                    throw error::http::StreamError(
                        get_stream_id(),
                        error::http::Http2ErrorCode::COMPRESSION_ERROR,
                        std::format("HPACK table index out of range: `{}`", e.what())
                    );
                }
                m_stream_helper.clear_trailer_block();

                fire_headers(trailers);
                extension_registry.for_each(
                    [&](auto& extension)
                    {
                        extension->on_trailers(get_stream_id(), trailers);
                    }
                );
            }
            return;
        }

        // Primary HEADERS block. Only decode if there's actually something buffered (see the
        // class-level warning about the empty-view edge case leaving the header block uncleared).
        if (!view.empty()) {
            try {
                // Full payload must decode in one go — a partial consume means the compressed
                // representation was somehow malformed.
                if (auto consumed = m_stream_helper.get_hpack().decode(view);
                    consumed < view.size()) {
                    throw error::http::StreamError(
                        get_stream_id(),
                        error::http::Http2ErrorCode::COMPRESSION_ERROR,
                        std::format(
                            "HPACK decoding did not consume entire payload: "
                            "consumed `{}` bytes but payload size is `{}` bytes",
                            consumed,
                            view.size()
                        )
                    );
                }
            } catch (error::http::Http2Exception& e) {
                // Generic HPACK decode failure — clear the block before rethrowing as a
                // StreamError so this stream's state doesn't linger half-decoded.
                m_stream_helper.clear_header_block();
                throw error::http::StreamError(
                    get_stream_id(),
                    error::http::Http2ErrorCode::COMPRESSION_ERROR,
                    std::format("HPACK decoding error `{}`", e.what())
                );
            } catch (std::out_of_range& e) {
                // Bad dynamic-table index specifically — same cleanup-then-rethrow shape.
                m_stream_helper.clear_header_block();
                throw error::http::StreamError(
                    get_stream_id(),
                    error::http::Http2ErrorCode::COMPRESSION_ERROR,
                    std::format("HPACK table index out of range: `{}`", e.what())
                );
            }
            // Clean decode — release the header block, and mark the primary block done so any
            // further HEADERS block routes to the trailers path above.
            m_stream_helper.clear_header_block();
            m_stream_helper.mark_primary_headers_done();

            // Fire per-field, then the assembled-request hook.
            fire_headers(m_stream_helper.get_request());
            extension_registry.for_each(
                [&](auto& extension)
                {
                    extension->on_request_incoming(get_stream_id(), m_stream_helper.get_request());
                }
            );
        }
    }

    /**
     * @brief Debits `size` bytes off the send or recv window, bubbling up to the connection.
     * @note Only enabled for `IsStreamBased`; the connection-level overload is the top of chain.
     * @warning The connection-level debit runs first; if it throws, this window is untouched.
     * @param size the byte count to debit from the window.
     * @param is_sender true to debit the send window, false to debit the recv window.
     * @throws error::http::StreamError if the send window is short or recv goes negative.
     */
    void consume_window(std::int32_t size, bool is_sender)
        requires IsStreamBased
    {
        m_telemetry->debug(
            "http2/stream",
            "stream {} consume window size={} sender={}",
            get_stream_id(),
            size,
            is_sender
        );

        // Connection-level window gets debited first — if that throws, this stream's own
        // window never gets touched (fixed check order, not independent).
        m_stream_helper.get_connection_stream().get().consume_window(size, is_sender);

        // Sender path — reject if this would exceed what we're still allowed to send.
        if (is_sender) {
            if (m_send_window < size) {
                throw error::http::StreamError(
                    get_stream_id(),
                    error::http::Http2ErrorCode::INTERNAL_ERROR,
                    "Attempted to send DATA exceeding flow control window"
                );
            }
            m_send_window -= size;
        } else {
            // Receiver path — debit first, then check for underflow after the fact.
            m_recv_window -= size;
            if (m_recv_window < 0) {
                throw error::http::StreamError(
                    get_stream_id(),
                    error::http::Http2ErrorCode::FLOW_CONTROL_ERROR,
                    "Receive window underflow"
                );
            }
        }
    }

    /**
     * @brief Connection-level window debit: same logic, nothing left to bubble up to.
     * @note Only enabled for `!IsStreamBased`.
     * @param size the byte count to debit from the window.
     * @param is_sender true to debit the send window, false to debit the recv window.
     * @throws error::http::StreamError if the send window is short or recv goes negative.
     */
    void consume_window(std::int32_t size, bool is_sender)
        requires(!IsStreamBased)
    {
        // Same sender-vs-receiver split as the stream-level overload, just with nothing
        // further to bubble up to since this IS the top of the chain.
        if (is_sender) {
            if (m_send_window < size) {
                throw error::http::StreamError(
                    get_stream_id(),
                    error::http::Http2ErrorCode::INTERNAL_ERROR,
                    "Attempted to send DATA exceeding flow control window"
                );
            }

            m_send_window -= size;
        } else {
            m_recv_window -= size;

            if (m_recv_window < 0) {
                throw error::http::StreamError(
                    get_stream_id(),
                    error::http::Http2ErrorCode::FLOW_CONTROL_ERROR,
                    "Receive window underflow"
                );
            }
        }
    }

    /**
     * @brief Whether `size` bytes of DATA may go out: state allows it and the window has room.
     * @param size the byte count you're asking about sending.
     * @return true if both the state machine and the send window allow it.
     */
    [[nodiscard]] bool can_send_data_of_size(std::int32_t size) const noexcept
    {
        return m_state_machine.can_send_data() && (m_send_window >= size);
    }

    /**
     * @brief Applies a WINDOW_UPDATE increment, propagating it to the connection stream too.
     * @note `increment` is unsigned, so the `<= 0` check is really `== 0`.
     * @param increment the window increment to apply. Must be nonzero.
     * @throws error::http::ConnectionError if `increment` is 0.
     * @throws error::http::StreamError if the send window would exceed `MAX_INITIAL_WINDOW_SIZE`.
     */
    void update_send_window(const std::uint32_t& increment)
    {
        // Zero increment is explicitly illegal per spec.
        if (increment <= 0) {
            throw error::http::ConnectionError(
                error::http::Http2ErrorCode::PROTOCOL_ERROR,
                "Window update increment must be positive",
                get_stream_id()
            );
        }

        // Reject if applying it would blow past the max legal window size.
        if (m_send_window + increment > MAX_INITIAL_WINDOW_SIZE) {
            throw error::http::StreamError(
                get_stream_id(),
                error::http::Http2ErrorCode::FLOW_CONTROL_ERROR,
                "Flow control window overflow"
            );
        }

        m_telemetry->debug(
            "http2/stream",
            "stream {} send_window +{} ={}",
            get_stream_id(),
            increment,
            m_send_window + increment
        );

        m_send_window += increment;
        // Stream-based instances also propagate the same increment down to the connection
        // stream so both tiers of flow control stay in sync.
        if constexpr (IsStreamBased) {
            m_stream_helper.get_connection_stream().get().update_send_window(increment);
        }
    }

    /**
     * @brief Whether the remote side has finished sending on this stream.
     * @note Only enabled for `IsStreamBased`; the connection stream has no such concept.
     * @return true if the remote side has sent END_STREAM.
     */
    [[nodiscard]] bool is_remote_done() const noexcept
        requires IsStreamBased
    {
        return m_stream_helper.get_is_remote_done();
    }

    /**
     * @brief Mutable access to this stream's request.
     * @note Only enabled for `IsStreamBased`.
     * @return the request.
     */
    [[nodiscard]] HttpRequest& get_request() noexcept
        requires IsStreamBased
    {
        return m_stream_helper.get_request();
    }

    /**
     * @brief Mutable access to this stream's response.
     * @note Only enabled for `IsStreamBased`.
     * @return the response.
     */
    [[nodiscard]] HttpResponse& get_response() noexcept
        requires IsStreamBased
    {
        return m_stream_helper.get_response();
    }

    /**
     * @brief Advances the state machine for a frame we're about to send, cleaning up on CLOSED.
     * @note Only enabled for `IsStreamBased`.
     * @note `is_local` is our send direction; pass false and the peer's response gets rejected.
     * @param type the frame type driving this transition.
     * @param flags the frame's raw flags byte.
     * @throws error::http::ConnectionError or error::http::StreamError per `advance()`.
     */
    void advance_send(const types::FrameType& type, const std::uint8_t& flags)
        requires IsStreamBased
    {
        // Drive the state machine forward for this outgoing frame — local direction.
        m_state_machine.advance(type, flags, true);
        // ...and release transient state immediately if that lands the stream in CLOSED.
        if (m_state_machine.is_closed()) {
            cleanup_resources();
        }
    }

    /**
     * @brief Whether the recv window has drained past halfway and wants a WINDOW_UPDATE.
     * @return true if the recv window is under half our advertised initial window size.
     */
    [[nodiscard]] bool needs_recv_window_update() const
    {
        // Our receive window is governed by the INITIAL_WINDOW_SIZE *we* advertised (local
        // settings), not the peer's.
        return m_recv_window <
               static_cast<std::int32_t>(m_local_settings.get().get_initial_window_size() / 2);
    }

    /**
     * @brief How much to top the recv window back up to its full initial size.
     * @return the increment that restores the recv window, or 0 if already full.
     */
    [[nodiscard]] std::uint32_t recv_window_increment() const
    {
        const auto TARGET =
            static_cast<std::int32_t>(m_local_settings.get().get_initial_window_size());
        if (TARGET <= m_recv_window) {
            return 0;
        }
        return static_cast<std::uint32_t>(TARGET - m_recv_window);
    }

    /**
     * @brief Credits the receive window after a WINDOW_UPDATE frame goes out.
     * @param increment the byte count advertised to the peer.
     */
    void apply_recv_window(std::uint32_t increment) noexcept
    {
        m_recv_window += static_cast<std::int32_t>(increment);
    }

    /**
     * @brief Current send window in bytes.
     * @return the send window.
     */
    [[nodiscard]] const std::int32_t& send_window() const noexcept
    {
        return m_send_window;
    }

    /**
     * @brief Current recv window in bytes.
     * @return the recv window.
     */
    [[nodiscard]] const std::int32_t& recv_window() const noexcept
    {
        return m_recv_window;
    }

    /**
     * @brief This stream's id.
     * @return the stream id.
     */
    [[nodiscard]] const std::uint32_t& get_stream_id() const noexcept
    {
        return m_state_machine.id();
    }

    /**
     * @brief Current stream state.
     * @return the stream's current state.
     */
    [[nodiscard]] const types::StreamState& get_state() const noexcept
    {
        return m_state_machine.get_state();
    }

private:
    using StreamHelper =
        std::conditional_t<IsStreamBased, StreamLevelHelper, ConnectionLevelHelper>;

    /**
     * @brief Handles a connection-level SETTINGS frame: ACK short-circuit, decode, reply.
     * @note Only enabled for `!IsStreamBased`; SETTINGS is never valid on a real stream.
     * @warning The payload range is bounded by `header.get_length()`; unbounded reads bleed on.
     * @param header the SETTINGS frame's header.
     * @param reader the reader positioned at the SETTINGS payload.
     * @param extension_registry receives `on_settings_ack()` / `on_remote_settings()`.
     * @return a SETTINGS ACK, or `std::nullopt` if the incoming frame was already an ACK.
     * @throws error::http::ConnectionError for a late non-ACK SETTINGS or a decode failure.
     */
    std::optional<FrameBuilder<types::FrameRole::SENDER>> handle_settings(
        const FrameHeader<types::FrameRole::RECEIVER>& header,
        ::io::buffering::BufferReader& reader,
        HttpExtensionRegistry& extension_registry
    )
        requires(!IsStreamBased)
    {
        // ACK short-circuit — nothing to decode, just mark our own settings acknowledged.
        if ((header.get_flags() & types::Flags::ACK) != 0) {
            m_telemetry->debug("http2/conn", "SETTINGS ACK");

            m_local_settings.get().set_state(SettingsState::ACKNOWLEDGED);

            extension_registry.for_each(
                [](auto& extension)
                {
                    extension->on_settings_ack();
                }
            );
            return std::nullopt;
        }

        // Guard — a second non-ACK SETTINGS after the initial exchange already finished is a
        // protocol violation.
        if (m_remote_settings.get().is_finished()) {
            throw error::http::ConnectionError(
                error::http::Http2ErrorCode::PROTOCOL_ERROR,
                "Received SETTINGS after initial exchange"
            );
        }

        std::uint32_t old_window = m_remote_settings.get().get_initial_window_size();

        // Decode the peer's SETTINGS payload and write the six negotiable fields back onto
        // m_remote_settings — apply_all() leaves lifecycle state (m_state, m_last_stream_id,
        // ping tracker, pending delta) untouched.
        // Bound the range to the frame's own payload: decoding off the raw reader walks straight
        // past the SETTINGS frame into whatever frames follow it, so the tail of the buffer gets
        // parsed as bogus settings entries.
        auto settings = reader | std::views::take(header.get_length()) | ReadSettingsAdaptor{*m_telemetry};
        m_remote_settings.get().apply_all(settings);

        // Let every extension observe the peer's applied settings — apply_all() carried the
        // vendor ids across too, so remote.get_vendor_settings() is populated.
        extension_registry.for_each(
            [&](auto& extension)
            {
                extension->on_remote_settings(m_remote_settings.get());
            }
        );

        std::uint32_t new_window = m_remote_settings.get().get_initial_window_size();

        // If the initial window changed, ripple the delta through every open stream's send
        // window and record it for Session::receive() to apply once this gets ACKed downstream.
        if (old_window != new_window) {
            std::int32_t delta =
                static_cast<std::int32_t>(new_window) - static_cast<std::int32_t>(old_window);

            update_send_window(delta);

            m_remote_settings.get().set_delta_window_on_settings(delta);
        }

        // Mark acknowledged and build the SETTINGS ACK to send back.
        m_remote_settings.get().set_state(SettingsState::ACKNOWLEDGED);
        auto setting_ack = Settings::generate_ack(*m_telemetry);

        m_telemetry->debug(
            "http2/conn",
            "SETTINGS applied window {}->{}  delta={}",
            old_window,
            new_window,
            new_window - old_window
        );

        return std::make_optional(setting_ack);
    }

    /**
     * @brief Resets per-stream transient state; called from the dtor and on CLOSED.
     */
    void cleanup_resources()
    {
        m_telemetry->debug("http2/stream", "stream {} cleanup", get_stream_id());

        // Recv buffer clears unconditionally; the continuation flag only exists on
        // stream-based instances, so that reset is gated behind the same compile-time check.
        if constexpr (IsStreamBased) {
            m_stream_helper.set_expecting_continuation(false);
        }
    }

    telemetry::Telemetry* m_telemetry{nullptr};
    StreamStateMachine m_state_machine;
    std::int32_t m_send_window;
    std::int32_t m_recv_window;
    std::reference_wrapper<Settings> m_local_settings;
    std::reference_wrapper<Settings> m_remote_settings;

    [[no_unique_address]] StreamHelper m_stream_helper;
};

} // namespace io::layer::http2

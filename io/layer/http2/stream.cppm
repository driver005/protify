module;
// TODO: Remove if std module is fixed i can not switch to libc++ for now so this is really killing
// me
#include <ranges>

export module io_layer_http2:stream;

import std;
import io_types;
import core_error;
import io_base_compressions;
import core_events;
import core_logger;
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
     * @brief Builds the connection-level `Stream`'s helper state, tracking whatever GOAWAY
     * error code should be reported if the connection needs to close.
     * @param connection_error_code the error code to report on GOAWAY, defaults to
     * NO_ERROR_CODE (clean shutdown).
     */
    ConnectionLevelHelper(
        error::http::Http2ErrorCode connection_error_code =
            error::http::Http2ErrorCode::NO_ERROR_CODE
    ) :
        m_connection_error_code{connection_error_code}
    {
    }

    /**
     * @brief Sets the error code to report if/when this connection sends GOAWAY.
     * @param error_code the error code to store.
     */
    void set_connection_error_code(error::http::Http2ErrorCode error_code) noexcept
    {
        m_connection_error_code = error_code;
    }

    /**
     * @brief Grabs the currently-tracked connection error code. Bet, plain getter.
     * @return the error code that'll be reported on GOAWAY.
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
     * @brief Builds the per-stream helper state — a fresh `HttpRequest`/`HttpResponse` pair for
     * `STREAM_ID`, an HPACK codec wired to the shared decode/encode tables plus this stream's
     * own request/response, and a live (not-yet-consumed) header block buffer ready to receive
     * HEADERS/CONTINUATION bytes.
     * @param STREAM_ID the stream this helper belongs to.
     * @param connection_stream reference to the shared connection-level stream, kept around so
     * DATA/window-update accounting can bubble up to it.
     * @param decoding_table the shared HPACK dynamic table for decoding incoming headers.
     * @param encoding_table the shared HPACK dynamic table for encoding outgoing headers.
     * @param is_server true on a server session (inbound HEADERS decode into the request),
     * false on a client session (inbound HEADERS decode into the response).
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
     * @brief The object inbound DATA belongs on: the request body on a server, the response body
     * on a client.
     * @return mutable buffer view for the role-appropriate incoming body.
     */
    [[nodiscard]] ::io::buffering::BufferView& get_incoming_body() noexcept
    {
        return m_is_server ? m_request.get_body() : m_response.get_body();
    }

    /**
     * @brief Flags whether this stream is mid-way through a HEADERS/PUSH_PROMISE block still
     * waiting on trailing CONTINUATION frames.
     * @param value true if more CONTINUATION frames are still expected.
     */
    void set_expecting_continuation(bool value) noexcept
    {
        m_expecting_continuation = value;
    }

    /**
     * @brief Flags whether the remote side is fully done sending on this stream (drives
     * `Session::receive()`'s decision to fire the response dispatch).
     * @param value true once the remote side has sent END_STREAM.
     */
    void set_remote_done(bool value) noexcept
    {
        m_remote_done = value;
    }

    /**
     * @brief Drops the header block buffer, marking it as already-consumed — this is what
     * makes `get_header_block()` throw on a second HEADERS collection attempt.
     */
    void clear_header_block() noexcept
    {
        m_header_block.reset();
    }

    /**
     * @brief Grabs mutable access to the pending header block buffer, for accumulating
     * HEADERS/CONTINUATION payload bytes into before they get HPACK-decoded.
     * @warning HTTP/2 only allows one HEADERS collection per stream lifecycle — a second
     * attempt (header block already cleared via `clear_header_block()`) is a straight
     * PROTOCOL_ERROR, not silently allowed. Trailers aren't a thing this tracks separately.
     * @return the live header block buffer.
     * @throws error::http::ConnectionError if the header block was already cleared (i.e. a
     * second collection of headers is being attempted on this stream).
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
     * @brief The trailers-aware counterpart to `get_header_block()`. The first HEADERS block
     * (before `m_primary_headers_done`) routes straight through to `get_header_block()` (same
     * single-collection guard). Once the primary headers are done, a further HEADERS block is
     * trailers, which accumulate into a separate lazily-created buffer — a legitimate second
     * collection, not a protocol error.
     * @return the live buffer HEADERS/CONTINUATION payload bytes should accumulate into.
     * @throws error::http::ConnectionError only via `get_header_block()` if the primary block
     * was already cleared but `m_primary_headers_done` wasn't set (the empty-primary edge case).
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
     * @brief Drops the trailer block buffer, marking it consumed — mirrors
     * `clear_header_block()`'s role but for the trailers path.
     */
    void clear_trailer_block() noexcept
    {
        m_trailer_block.reset();
    }

    /**
     * @brief Marks the primary (request/response) HEADERS block as decoded, so any further
     * HEADERS block on this stream is treated as trailers.
     */
    void mark_primary_headers_done() noexcept
    {
        m_primary_headers_done = true;
    }

    /**
     * @brief Whether the primary HEADERS block has already been decoded on this stream.
     * @return true once `mark_primary_headers_done()` has run.
     */
    [[nodiscard]] bool primary_headers_done() const noexcept
    {
        return m_primary_headers_done;
    }

    /**
     * @brief Grabs the shared connection-level stream this stream's window accounting bubbles
     * up through. Lowkey the glue between per-stream and connection-wide flow control.
     * @return a reference wrapper to the connection-level stream.
     */
    std::reference_wrapper<Stream<false>> get_connection_stream() noexcept
    {
        return m_connection_stream;
    }

    /**
     * @brief Grabs mutable access to this stream's request.
     * @return the request.
     */
    HttpRequest& get_request() noexcept
    {
        return m_request;
    }

    /**
     * @brief Grabs mutable access to this stream's response.
     * @return the response.
     */
    HttpResponse& get_response() noexcept
    {
        return m_response;
    }

    /**
     * @brief Grabs mutable access to this stream's HPACK codec.
     * @return the HPACK codec.
     */
    codec::hpack::Hpack<>& get_hpack() noexcept
    {
        return m_hpack;
    }

    /**
     * @brief Checks whether this stream is still waiting on trailing CONTINUATION frames.
     * @return true if more CONTINUATION frames are expected.
     */
    [[nodiscard]] bool get_expecting_continuation() const noexcept
    {
        return m_expecting_continuation;
    }

    /**
     * @brief Checks whether the remote side has finished sending on this stream.
     * @return true if END_STREAM's already been received.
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
     * @brief Connection-level ctor — builds the special stream-id-0 `Stream` that handles
     * connection-scoped frames (SETTINGS, PING, GOAWAY, connection-level WINDOW_UPDATE). State
     * machine starts pinned to id 0, send/recv windows seeded from the remote's advertised
     * initial window size.
     * @note Only enabled `requires(!IsStreamBased)` — the stream-level ctor right below covers
     * `IsStreamBased = true`. Mutually exclusive overloads via the requires-clause, same
     * pattern as `Handshake::process()`.
     * @param local_settings reference to the session's local settings.
     * @param remote_settings reference to the session's remote settings, used to seed the
     * initial flow-control windows.
     */
    Stream(
        std::reference_wrapper<Settings> local_settings,
        std::reference_wrapper<Settings> remote_settings
    )
        requires(!IsStreamBased)
        :
        m_state_machine{StreamStateMachine{0}},
        m_send_window{static_cast<std::int32_t>(remote_settings.get().get_initial_window_size())},
        m_recv_window{static_cast<std::int32_t>(remote_settings.get().get_initial_window_size())},
        m_local_settings{local_settings},
        m_remote_settings{remote_settings},
        m_stream_helper{ConnectionLevelHelper{error::http::Http2ErrorCode::NO_ERROR_CODE}}
    {
    }

    /**
     * @brief Stream-level ctor — builds a real per-request `Stream` bound to `STREAM_ID`, with
     * parity validated up front against `is_client_initiated` (RFC 9113 §5.1.1: client streams
     * are odd, server-initiated ones are even).
     * @note Only enabled `requires(IsStreamBased)` — the connection-level ctor above covers
     * `IsStreamBased = false`.
     * @warning `is_client_initiated` defaults to `true`, and the two branches throw *different*
     * error types for what's conceptually the same class of violation — a bad-parity client
     * stream id throws `ConnectionError{PROTOCOL_ERROR}`, but a bad-parity server-initiated one
     * throws `ConnectionError{INTERNAL_ERROR}`. Worth knowing if you're catching by error code
     * upstream, they're not symmetric.
     * @param STREAM_ID the stream id this instance represents.
     * @param connection_stream reference to the shared connection-level stream.
     * @param decoding_table the shared HPACK dynamic table for decoding.
     * @param encoding_table the shared HPACK dynamic table for encoding.
     * @param local_settings reference to the session's local settings.
     * @param remote_settings reference to the session's remote settings, used to seed the
     * initial flow-control windows.
     * @param is_client_initiated true if `STREAM_ID` should be validated as client-initiated
     * (odd), false to validate as server-initiated (even). Defaults to true.
     * @throws error::http::ConnectionError if `STREAM_ID`'s parity doesn't match
     * `is_client_initiated`.
     */
    Stream(
        const std::uint32_t STREAM_ID,
        Stream<false>& connection_stream,
        std::reference_wrapper<codec::hpack::HPackTable> decoding_table,
        std::reference_wrapper<codec::hpack::HPackTable> encoding_table,
        std::reference_wrapper<Settings> local_settings,
        std::reference_wrapper<Settings> remote_settings,
        bool is_client_initiated = true,
        bool is_server = true
    )
        requires IsStreamBased
        :
        m_state_machine{StreamStateMachine{STREAM_ID}},
        m_send_window{static_cast<std::int32_t>(remote_settings.get().get_initial_window_size())},
        m_recv_window{static_cast<std::int32_t>(remote_settings.get().get_initial_window_size())},
        m_local_settings{local_settings},
        m_remote_settings{remote_settings},
        m_stream_helper{
            StreamLevelHelper{
                STREAM_ID, connection_stream, decoding_table, encoding_table, is_server}
        }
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
     * @brief Dtor — runs the same cleanup as `cleanup_resources()`, clearing the receive
     * buffer and (stream-based only) the continuation-expected flag. No drama, clean motion.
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
     * @brief Connection-level frame receiver — handles WINDOW_UPDATE, GOAWAY, PING, SETTINGS
     * at the connection scope; DATA/HEADERS/PUSH_PROMISE/CONTINUATION/RST_STREAM are all
     * rejected outright since they're never valid on the connection-level stream.
     * @note Only enabled `requires(!IsStreamBased)`. The stream-based overload right below
     * handles `IsStreamBased = true` — same name, mutually exclusive via requires-clause.
     * @warning PRIORITY throws unconditionally here — this implementation doesn't support
     * PRIORITY frames at all (deprecated in RFC 9113), so receiving one is treated the same as
     * a genuinely malformed connection-level frame.
     * @tparam Role the sender/receiver role tag on the incoming `FrameHeader`.
     * @param header the already-parsed frame header.
     * @param reader the reader positioned at the frame's payload — gets consumed by exactly
     * `header.get_length()` bytes before returning, regardless of frame type.
     * @return a reply frame to send back (SETTINGS ACK, PING ACK, or an echoed GOAWAY), or
     * `std::nullopt` if nothing needs sending back for this frame.
     * @throws error::http::ConnectionError for PRIORITY, or for any stream-scoped frame type
     * received at connection level.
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

        core::logger::debug(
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

                    core::logger::debug("http2/conn", "WINDOW_UPDATE increment={}", increment);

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
                    core::logger::debug(
                        "http2/conn",
                        "GOAWAY last_stream={} code={}",
                        header.get_stream_id(),
                        m_stream_helper.get_connection_error_code()
                    );

                    m_remote_settings.get().set_last_stream_id(header.get_stream_id());

                    auto payload =
                        std::views::empty<std::byte> |
                        io::shared_codec::endian::WriteBigEndianAdaptor<std::uint32_t>{header.get_stream_id()} |
                        io::shared_codec::endian::WriteBigEndianAdaptor<std::uint32_t>{
                            std::to_underlying(m_stream_helper.get_connection_error_code())
                        };

                    response = FrameBuilder<types::FrameRole::SENDER>{}
                                   .add_type(types::FrameType::GOAWAY)
                                   .add_flags(0)
                                   .add_stream_id(0)
                                   .add_payload(payload)
                                   .build();
                    break;
                }

            case types::FrameType::PING:
                {
                    core::logger::debug("http2/conn", "PING flags={}", header.get_flags());

                    const auto& flags = header.get_flags();

                    // ACK — a reply to a PING we sent earlier, feed it to the round-trip tracker.
                    // Non-ACK — peer's pinging us, echo the same 8 bytes back with ACK set.
                    if (flags & types::Flags::ACK) {
                        auto payload_array = reader | std::views::take(8) |
                                             std::ranges::to<std::vector<std::byte>>();
                        if (!m_remote_settings.get().get_ping_tracker().on_ack(payload_array)) {
                            core::logger::warning("http2/conn", "unsolicited PING ACK, ignoring");
                            core::events::publish("http2.stream.unsolicited_ping_ack");
                        }
                    } else {
                        m_remote_settings.get().get_ping_tracker().note_activity();

                        core::logger::debug("http2/conn", "PING sending ACK");

                        response = FrameBuilder<types::FrameRole::SENDER>{}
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
                        bool end_stream =
                            (header.get_flags() & types::Flags::END_STREAM) != 0;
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
     * @brief Stream-level frame receiver — the workhorse for per-request frame handling: runs
     * the frame through `m_state_machine.advance()` first (so illegal transitions throw before
     * any data gets touched), then dispatches DATA into the request body, HEADERS/PUSH_PROMISE/
     * CONTINUATION into the header block (decoding via `handle_header()` once END_HEADERS
     * lands), WINDOW_UPDATE into send-window accounting, and RST_STREAM into an immediate
     * cleanup + rethrow as `StreamError`. Marks the stream remote-done once HALF_CLOSED_REMOTE
     * is reached, and runs cleanup if the state machine lands on CLOSED.
     * @note Only enabled `requires(IsStreamBased)` — see the connection-level overload above
     * for `IsStreamBased = false`.
     * @warning If `m_stream_helper.get_expecting_continuation()` is true and a non-CONTINUATION
     * frame shows up, that's an immediate PROTOCOL_ERROR before the state machine even runs —
     * HEADERS fragments can't be interleaved with other frame types on the same stream, RFC
     * 9113 §6.10 is strict about this.
     * @warning PRIORITY, SETTINGS, PING, and GOAWAY are all rejected here — this stream-level
     * path is exclusively for per-request frame types, the connection-scoped ones only belong
     * on the connection-level `receive()` overload above.
     * @tparam Role the sender/receiver role tag on the incoming `FrameHeader`.
     * @param header the already-parsed frame header.
     * @param reader the reader positioned at the frame's payload — gets consumed by exactly
     * `header.get_length()` bytes before returning.
     * @throws error::http::ConnectionError for illegal state transitions, unexpected
     * CONTINUATION interleaving, incomplete DATA/HEADERS reads, or frame types not valid at
     * stream level (PRIORITY/SETTINGS/PING/GOAWAY).
     * @throws error::http::StreamError on RST_STREAM (stream reset by the peer), or on a
     * flow-control window violation.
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

        core::logger::debug(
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
                                response = FrameBuilder<types::FrameRole::SENDER>{}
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

                        core::logger::debug(
                            "http2/stream",
                            "stream {} {} {} bytes",
                            get_stream_id(),
                            type,
                            view.size()
                        );
                    } else {
                        m_stream_helper.set_expecting_continuation(true);

                        core::logger::debug(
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

                    core::logger::debug(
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
                    auto error_code =
                        reader | std::views::take(4) | io::shared_codec::endian::ReadBigEndianAdaptor<>{};

                    extension_registry.for_each(
                        [&](auto& extension)
                        {
                            extension->on_stream_reset(get_stream_id(), error_code);
                        }
                    );

                    cleanup_resources();

                    throw error::http::StreamError(
                        get_stream_id(),
                        error::http::get_http2_error_code(error_code),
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
                        bool end_stream =
                            (header.get_flags() & types::Flags::END_STREAM) != 0;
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
     * @brief Fires once a full header block (HEADERS + any CONTINUATION frames) has arrived —
     * HPACK-decodes `view` straight into `m_request`/`m_response` via the wired-up `Hpack<>`
     * codec, then clears the header block so a second attempt on this stream gets rejected by
     * `get_header_block()`'s guard.
     * @warning If `view` is empty when this runs (an END_HEADERS-flagged frame with zero
     * payload bytes, first frame in the block), the entire body — decode AND
     * `clear_header_block()` — gets skipped by the `if (view.size() > 0)` guard. That leaves
     * the header block un-cleared even though END_HEADERS already fired, meaning a genuinely
     * illegal second HEADERS collection on this stream would slip right past
     * `get_header_block()`'s "already consumed" check instead of getting rejected. Edge case,
     * but a real gap in the double-collection guard.
     * @note A second HEADERS block on the same stream (after `mark_primary_headers_done()`) is
     * treated as trailers: decoded into a throwaway request via the shared HPACK decoding table
     * (so dynamic-table state stays in sync regardless of which object the fields land in) and
     * handed to `IHttpExtension::on_trailers()`. The primary block decodes into `m_request` and
     * fires `on_request_incoming()`. Both paths fire `on_header_added()` per decoded field.
     * @param view the accumulated header block bytes to decode.
     * @param extension_registry the registry whose extensions get the per-field / request /
     * trailers hooks.
     * @throws error::http::StreamError if HPACK decoding doesn't consume the entire payload, or
     * if decoding itself fails (compression error or a bad dynamic-table index).
     */
    void handle_header(
        ::io::buffering::BufferView& view,
        HttpExtensionRegistry& extension_registry
    )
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
                            header_name = interfaces::io::types::token_to_string(field->get_name());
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
     * @brief Stream-level flow-control accounting — debits `size` bytes off the send or recv
     * window, and bubbles the same debit up to the connection-level stream since HTTP/2 flow
     * control is two-tiered (both a stream window AND a connection-wide window have to have
     * room).
     * @note Only enabled `requires(IsStreamBased)` — the connection-level overload right below
     * handles `IsStreamBased = false` and doesn't bubble anywhere further up (it IS the top).
     * @warning Call order matters here: the connection-level debit happens *before* this
     * stream's own send-window check. If the connection-level `consume_window()` throws (it
     * shares this same window-violation logic), this stream's window never gets touched at all
     * — the two windows can only ever be checked in that fixed order, not independently.
     * @param size the byte count to debit from the window.
     * @param is_sender true to debit the send window (our outgoing data), false to debit the
     * recv window (data received from the peer).
     * @throws error::http::StreamError if debiting the send window would exceed what's
     * available, or if debiting the recv window drives it negative.
     */
    void consume_window(std::int32_t size, bool is_sender)
        requires IsStreamBased
    {
        core::logger::debug(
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
     * @brief Connection-level flow-control accounting — same debit logic as the stream-level
     * overload above, but this is the top of the chain, nothing further to bubble up to.
     * @note Only enabled `requires(!IsStreamBased)`.
     * @param size the byte count to debit from the window.
     * @param is_sender true to debit the send window, false to debit the recv window.
     * @throws error::http::StreamError if debiting the send window would exceed what's
     * available, or if debiting the recv window drives it negative.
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
     * @brief Checks both preconditions for sending `size` bytes of DATA — legal stream state
     * (per `StreamStateMachine::can_send_data()`) AND enough send-window room. Both gotta be
     * true, no half-measures.
     * @param size the byte count you're asking about sending.
     * @return true if both the state machine and the send window allow it.
     */
    [[nodiscard]] bool can_send_data_of_size(std::int32_t size) const noexcept
    {
        return m_state_machine.can_send_data() && (m_send_window >= size);
    }

    /**
     * @brief Applies a WINDOW_UPDATE increment to the send window, propagating it down to the
     * connection-level stream too when this is a stream-based instance.
     * @note `increment` is unsigned, so the `<= 0` check below is really just an `== 0` check —
     * there's no way for an unsigned value to go negative, that's not a bug, just worth not
     * misreading the comparison as a sign check.
     * @param increment the window increment to apply. Must be nonzero.
     * @throws error::http::ConnectionError if `increment` is 0.
     * @throws error::http::StreamError if applying `increment` would push the send window past
     * `MAX_INITIAL_WINDOW_SIZE` (2^31-1).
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

        core::logger::debug(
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
     * @brief Checks whether the remote side has finished sending on this stream — thin
     * pass-through to the stream helper's flag.
     * @note Only enabled `requires(IsStreamBased)` — the connection-level stream doesn't track
     * this concept.
     * @return true if the remote side has sent END_STREAM.
     */
    [[nodiscard]] bool is_remote_done() const noexcept
        requires IsStreamBased
    {
        return m_stream_helper.get_is_remote_done();
    }

    /**
     * @brief Grabs mutable access to this stream's request.
     * @note Only enabled `requires(IsStreamBased)`.
     * @return the request.
     */
    [[nodiscard]] HttpRequest& get_request() noexcept
        requires IsStreamBased
    {
        return m_stream_helper.get_request();
    }

    /**
     * @brief Grabs mutable access to this stream's response.
     * @note Only enabled `requires(IsStreamBased)`.
     * @return the response.
     */
    [[nodiscard]] HttpResponse& get_response() noexcept
        requires IsStreamBased
    {
        return m_stream_helper.get_response();
    }

    /**
     * @brief Advances the state machine for a frame *we're* about to send, cleaning up if that
     * lands the stream in CLOSED.
     * @note Only enabled `requires(IsStreamBased)`.
     * @note `is_local` is `true` here: this method is specifically for frames the local side is
     * sending. It used to pass `false`, which routed an END_STREAM transition to
     * HALF_CLOSED_REMOTE — the state then claimed the *peer* had half-closed, so the first
     * response frame coming back was rejected as "DATA/HEADERS on half-closed (remote) stream".
     * @param type the frame type driving this transition.
     * @param flags the frame's raw flags byte.
     * @throws error::http::ConnectionError or error::http::StreamError per
     * `StreamStateMachine::advance()`'s usual rules.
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
     * @brief Checks whether this stream's receive window has drained past the halfway point
     * and could use a WINDOW_UPDATE to top it back up. Bet, standard flow-control housekeeping.
     * @return true if the recv window is under half the remote's initial window size.
     */
    [[nodiscard]] bool needs_recv_window_update() const
    {
        // Our receive window is governed by the INITIAL_WINDOW_SIZE *we* advertised (local
        // settings), not the peer's.
        return m_recv_window < static_cast<std::int32_t>(
                                   m_local_settings.get().get_initial_window_size() / 2
                               );
    }

    /**
     * @brief Computes how much to top the recv window back up to its full initial size.
     * @return the increment that would restore the recv window to the remote's initial window
     * size.
     */
    [[nodiscard]] std::uint32_t recv_window_increment() const
    {
        const auto TARGET = static_cast<std::int32_t>(
            m_local_settings.get().get_initial_window_size()
        );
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
     * @brief Grabs the current send window.
     * @return the send window, in bytes (may be used for either DATA-sending eligibility
     * checks or just introspection).
     */
    [[nodiscard]] const std::int32_t& send_window() const noexcept
    {
        return m_send_window;
    }

    /**
     * @brief Grabs the current recv window.
     * @return the recv window, in bytes.
     */
    [[nodiscard]] const std::int32_t& recv_window() const noexcept
    {
        return m_recv_window;
    }

    /**
     * @brief Grabs this stream's id. Straightforward W of a getter.
     * @return the stream id.
     */
    [[nodiscard]] const std::uint32_t& get_stream_id() const noexcept
    {
        return m_state_machine.id();
    }

    /**
     * @brief Grabs the current stream state.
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
     * @brief Handles an incoming SETTINGS frame at the connection level — ACKs get their own
     * short-circuit path (marks local settings as acknowledged, nothing else to do), non-ACKs
     * get decoded, written back onto `m_remote_settings` via `Settings::apply_all()`, diffed
     * for an INITIAL_WINDOW_SIZE change (which needs to ripple through to every open stream's
     * send window via `update_send_window()`), then get a SETTINGS ACK built to send back.
     * @note Only enabled `requires(!IsStreamBased)` — SETTINGS is connection-scoped, never
     * valid on a real stream (see the stream-level `receive()` override which rejects it
     * outright).
     * @param header the SETTINGS frame's header.
     * @param reader the reader positioned at the SETTINGS payload.
     * @param extension_registry the registry whose extensions get `on_settings_ack()` /
     * `on_remote_settings()`.
     * @return a SETTINGS ACK to send back, or `std::nullopt` if the incoming frame was itself
     * already an ACK (nothing to reply to).
     * @throws error::http::ConnectionError if a non-ACK SETTINGS arrives after the initial
     * exchange already finished, or if decoding the payload fails (see `Settings::apply()`).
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
            core::logger::debug("http2/conn", "SETTINGS ACK");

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
        auto settings =
            reader | std::views::take(header.get_length()) | ReadSettingsAdaptor{};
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
        auto setting_ack = Settings::generate_ack();

        core::logger::debug(
            "http2/conn",
            "SETTINGS applied window {}->{}  delta={}",
            old_window,
            new_window,
            new_window - old_window
        );

        return std::make_optional(setting_ack);
    }

    /**
     * @brief Resets per-stream transient state — for stream-based instances resets the
     * expecting-continuation flag so a fresh HEADERS block can start clean. Called from the
     * dtor and from both `receive()` overloads whenever the state machine lands on CLOSED.
     */
    void cleanup_resources()
    {
        core::logger::debug("http2/stream", "stream {} cleanup", get_stream_id());

        // Recv buffer clears unconditionally; the continuation flag only exists on
        // stream-based instances, so that reset is gated behind the same compile-time check.
        if constexpr (IsStreamBased) {
            m_stream_helper.set_expecting_continuation(false);
        }
    }

    StreamStateMachine m_state_machine;
    std::int32_t m_send_window;
    std::int32_t m_recv_window;
    std::reference_wrapper<Settings> m_local_settings;
    std::reference_wrapper<Settings> m_remote_settings;

    [[no_unique_address]] StreamHelper m_stream_helper;
};

} // namespace io::layer::http2

module;
// TODO: Remove if std module is fixed i can not switch to libc++ for now so this is really killing
// me
#include <ranges>

export module io_layer_http2:stream_level_helper;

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



export namespace io::layer::http2 {

template<bool IsStreamBased = true>
class Stream;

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

} // namespace io::layer::http2

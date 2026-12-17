module;
#include <cstddef>
#include <iterator>
#include <print>
#include <ranges>
#include <utility>
export module io_layer_http2:frame_header;

import std;
import io_types;
import error;
import io_base_compressions;
import telemetry;
import shared;
import :consts;


export namespace io::layer::http2 {

template<types::FrameRole Role>
class FrameHeader
{
public:
    /**
     * @brief Zeroed header, type DATA. Not valid on its own; a builder starting point.
     */
    FrameHeader() :
        m_length{0},
        m_type{types::FrameType::DATA},
        m_flags{0},
        m_stream_id{0}
    {
    }

    /**
     * @brief Builds a fully populated header in one shot.
     * @param length the frame payload length.
     * @param type the frame type.
     * @param flags the frame flags byte.
     * @param stream_id the stream id; the reserved top bit is masked off.
     */
    FrameHeader(
        std::uint32_t length,
        types::FrameType type,
        std::uint8_t flags,
        std::uint32_t stream_id
    ) :
        m_length{length},
        m_type{type},
        m_flags{flags},
        m_stream_id{0}
    {
        set_stream_id(stream_id);
    }

    /**
     * @brief Builder chain: sets the payload length.
     * @param len the length to set.
     * @return `*this`, moved, so the chain keeps going.
     */
    FrameHeader&& add_length(std::uint32_t len) && noexcept
    {
        m_telemetry.debug("FrameHeader", "len={}", len);

        m_length = len;
        return std::move(*this);
    }

    /**
     * @brief Builder chain: sets the frame type.
     * @param type the type to set.
     * @return `*this`, moved, so the chain keeps going.
     */
    FrameHeader&& add_type(types::FrameType type) && noexcept
    {
        m_telemetry.debug("FrameHeader", "type={}", type);

        m_type = type;
        return std::move(*this);
    }

    /**
     * @brief Builder chain: sets the raw flags byte.
     * @param flags the flags to set.
     * @return `*this`, moved, so the chain keeps going.
     */
    FrameHeader&& add_flags(std::uint8_t flags) && noexcept
    {
        m_telemetry.debug("FrameHeader", "flags={}", flags);

        m_flags = flags;
        return std::move(*this);
    }

    /**
     * @brief Builder chain: sets the stream id, masked through `set_stream_id()`.
     * @param stream_id the stream id to set.
     * @return `*this`, moved, so the chain keeps going.
     */
    FrameHeader&& add_stream_id(std::uint32_t stream_id) && noexcept
    {
        m_telemetry.debug("FrameHeader", "stream_id={}", stream_id);

        set_stream_id(stream_id);
        return std::move(*this);
    }

    /**
     * @brief Runs the per-type validator for `m_type`; SENDER PUSH_PROMISE needs an even id.
     * @warning RFC 9113's conformance gate, and nothing calls it. Verify where validation happens.
     * @throws error::http::ConnectionError for an odd-id SENDER PUSH_PROMISE or a validator.
     */
    void validate() const
    {
        m_telemetry.debug("FrameBuilder", "validate type={} stream={}", m_type, m_stream_id);

        // Cross-cutting check that lives outside the per-type switch below — server push over
        // an odd stream id is illegal regardless of which validate_* would otherwise run.
        if constexpr (Role == types::FrameRole::SENDER) {
            if (m_stream_id % 2 != 0) {
                if (m_type == types::FrameType::PUSH_PROMISE) {
                    throw error::http::ConnectionError(
                        error::http::Http2ErrorCode::INTERNAL_ERROR,
                        "Server-initiated PUSH_PROMISE must use even stream ID"
                    );
                }
            }
        }

        // Fan out to the type-specific validator, bet — everything else is a no-op default.
        switch (m_type) {
            case types::FrameType::DATA:
                validate_data();
                break;
            case types::FrameType::HEADERS:
                validate_headers();
                break;
            case types::FrameType::PRIORITY:
                validate_priority();
                break;
            case types::FrameType::RST_STREAM:
                validate_rst_stream();
                break;
            case types::FrameType::SETTINGS:
                validate_settings();
                break;
            case types::FrameType::PUSH_PROMISE:
                validate_push_promise();
                break;
            case types::FrameType::PING:
                validate_ping();
                break;
            case types::FrameType::GOAWAY:
                validate_goaway();
                break;
            case types::FrameType::WINDOW_UPDATE:
                validate_window_update();
                break;
            case types::FrameType::CONTINUATION:
                validate_continuation();
                break;
            default:
                break;
        }
    }

    /**
     * @brief Checks that the payload bytes read match the declared `m_length`.
     * @param actual_size the number of payload bytes actually present.
     * @throws error::http::ConnectionError if `actual_size` doesn't equal `m_length`.
     */
    void validate_payload_size(std::size_t actual_size) const
    {
        if (actual_size != m_length) {
            throw error::http::ConnectionError(
                error::http::Http2ErrorCode::INTERNAL_ERROR,
                std::format(
                    "Payload size mismatch for frame type {}: expected {}, got {}",
                    std::to_underlying(m_type),
                    m_length,
                    actual_size
                ),
                get_stream_id()
            );
        }
    }

    /**
     * @brief Rejects a pad length that leaves no room for actual payload.
     * @param actual_size the declared pad length pulled off the wire.
     * @throws error::http::ConnectionError if `actual_size` is not strictly less than `m_length`.
     */
    void validate_padding(std::uint32_t actual_size) const
    {
        if (actual_size >= m_length) {
            throw error::http::ConnectionError(
                error::http::Http2ErrorCode::PROTOCOL_ERROR,
                "Padding exceeds frame ",
                get_stream_id()
            );
        }
    }

    /**
     * @brief Whether END_STREAM is set.
     * @return true if END_STREAM is set on this frame.
     */
    [[nodiscard]] bool is_end_stream() const noexcept
    {
        return (m_flags & types::Flags::END_STREAM) != 0;
    }

    /**
     * @brief Whether PADDED is set.
     * @return true if PADDED is set on this frame.
     */
    [[nodiscard]] bool is_padded() const noexcept
    {
        return (m_flags & types::Flags::PADDED) != 0;
    }

    /**
     * @brief Fixed header wire size; 9 bytes regardless of type or length.
     * @return `HEADER_SIZE` (9).
     */
    [[nodiscard]] constexpr std::size_t get_header_length() const noexcept
    {
        return HEADER_SIZE;
    }

    /**
     * @brief Full on-wire size: 9-byte header plus declared payload.
     * @return `get_header_length() + get_length()`.
     */
    [[nodiscard]] std::size_t get_size() const noexcept
    {
        return get_header_length() + m_length;
    }

    /**
     * @brief Declared payload length.
     * @return the payload length in bytes.
     */
    [[nodiscard]] const std::uint32_t& get_length() const noexcept
    {
        return m_length;
    }

    /**
     * @brief The frame type.
     * @return the frame type.
     */
    [[nodiscard]] const types::FrameType& get_type() const noexcept
    {
        return m_type;
    }

    /**
     * @brief The raw flags byte.
     * @return the flags byte.
     */
    [[nodiscard]] const std::uint8_t& get_flags() const noexcept
    {
        return m_flags;
    }

    /**
     * @brief The stream id.
     * @return the stream id, already masked to 31 bits.
     */
    [[nodiscard]] const std::uint32_t& get_stream_id() const noexcept
    {
        return m_stream_id;
    }

    /**
     * @brief Sets the payload length directly, no validation — that's `validate()`'s job.
     * @param len the length to store.
     */
    void set_length(std::uint32_t len) noexcept
    {
        m_length = len;
    }

    /**
     * @brief Sets the frame type directly.
     * @param type the type to store.
     */
    void set_type(types::FrameType type) noexcept
    {
        m_type = type;
    }

    /**
     * @brief Sets the raw flags byte directly.
     * @param flags the flags to store.
     */
    void set_flags(std::uint8_t flags) noexcept
    {
        m_flags = flags;
    }

    /**
     * @brief Sets the stream id, clipping the reserved high bit (RFC 9113 §4.1).
     * @param new_id the raw stream id to store; only the low 31 bits survive.
     */
    void set_stream_id(std::uint32_t new_id) noexcept
    {
        m_stream_id = new_id & 0x7F'FF'FF'FF;
    }

private:
    /**
     * @brief DATA rules: never stream 0, only END_STREAM|PADDED, PADDED needs a payload byte.
     * @throws error::http::ConnectionError if the stream id is 0 or flags are unexpected.
     * @throws error::http::ConnectionError if PADDED is set but `m_length` is too short.
     */
    void validate_data() const
    {
        // DATA always belongs to a real stream, never the connection-level stream 0.
        if (m_stream_id == 0) {
            throw error::http::ConnectionError(
                error::http::Http2ErrorCode::PROTOCOL_ERROR,
                "DATA on stream 0"
            );
        }
        // Only END_STREAM/PADDED are legal bits for this frame type.
        if ((m_flags & ~(types::Flags::END_STREAM | types::Flags::PADDED)) != 0) {
            throw error::http::ConnectionError(
                error::http::Http2ErrorCode::PROTOCOL_ERROR,
                "Invalid flags for DATA",
                m_stream_id
            );
        }

        // PADDED needs room for at least the pad-length prefix octet itself.
        if ((m_flags & types::Flags::PADDED) != 0) {
            if (m_length < 1) {
                throw error::http::ConnectionError(
                    error::http::Http2ErrorCode::FRAME_SIZE_ERROR,
                    "DATA too short for padding",
                    m_stream_id
                );
            }
        }
    }

    /**
     * @brief HEADERS rules: never stream 0, four legal flags, minimum length scales with them.
     * @warning The padding check is copy-pasted and still says "DATA too short for padding".
     * @throws error::http::ConnectionError if stream 0, bad flags, or `m_length` below minimum.
     */
    void validate_headers() const
    {
        // HEADERS always belongs to a real stream, never stream 0.
        if (m_stream_id == 0) {
            throw error::http::ConnectionError(
                error::http::Http2ErrorCode::PROTOCOL_ERROR,
                "HEADERS on stream 0"
            );
        }

        // Only these four bits are legal for HEADERS.
        if ((m_flags & ~(types::Flags::END_STREAM | types::Flags::END_HEADERS |
                         types::Flags::PADDED | types::Flags::PRIORITY)) != 0) {
            throw error::http::ConnectionError(
                error::http::Http2ErrorCode::PROTOCOL_ERROR,
                "Invalid flags for HEADERS",
                m_stream_id
            );
        }

        // Minimum length scales with which optional fields are actually present.
        std::uint32_t min_len = 0;
        if ((m_flags & types::Flags::PADDED) != 0) {
            min_len += 1;
        }
        if ((m_flags & types::Flags::PRIORITY) != 0) {
            min_len += 5;
        }

        if (m_length < min_len) {
            throw error::http::ConnectionError(
                error::http::Http2ErrorCode::FRAME_SIZE_ERROR,
                "HEADERS length too short",
                m_stream_id
            );
        }

        // Same padding-room check DATA does — needs at least the pad-length prefix octet.
        if ((m_flags & types::Flags::PADDED) != 0) {
            if (m_length < 1) {
                throw error::http::ConnectionError(
                    error::http::Http2ErrorCode::FRAME_SIZE_ERROR,
                    "DATA too short for padding",
                    m_stream_id
                );
            }
        }
    }

    /**
     * @brief PRIORITY rules: never stream 0, zero flags, exactly 5 payload bytes.
     * @note Likely dead code: both `receive()` overloads reject PRIORITY before validation.
     * @throws error::http::ConnectionError if stream 0, flags nonzero, or length isn't 5.
     */
    void validate_priority() const
    {
        // Stream id, flags, and length all get their own dedicated check — no shortcuts here.
        if (m_stream_id == 0) {
            throw error::http::ConnectionError(
                error::http::Http2ErrorCode::PROTOCOL_ERROR,
                "PRIORITY on stream 0"
            );
        }
        if (m_flags != 0) {
            throw error::http::ConnectionError(
                error::http::Http2ErrorCode::PROTOCOL_ERROR,
                "PRIORITY flags must be 0",
                m_stream_id
            );
        }
        if (m_length != 5) {
            throw error::http::ConnectionError(
                error::http::Http2ErrorCode::FRAME_SIZE_ERROR,
                "PRIORITY length must be 5",
                m_stream_id
            );
        }
    }

    /**
     * @brief RST_STREAM rules: never stream 0, zero flags, exactly 4 payload bytes.
     * @throws error::http::ConnectionError if stream 0, flags nonzero, or length isn't 4.
     */
    void validate_rst_stream() const
    {
        // Same three-check shape as PRIORITY — stream, flags, length.
        if (m_stream_id == 0) {
            throw error::http::ConnectionError(
                error::http::Http2ErrorCode::PROTOCOL_ERROR,
                "RST_STREAM on stream 0"
            );
        }
        if (m_flags != 0) {
            throw error::http::ConnectionError(
                error::http::Http2ErrorCode::PROTOCOL_ERROR,
                "RST_STREAM flags must be 0",
                m_stream_id
            );
        }
        if (m_length != 4) {
            throw error::http::ConnectionError(
                error::http::Http2ErrorCode::FRAME_SIZE_ERROR,
                "RST_STREAM length must be 4",
                m_stream_id
            );
        }
    }

    /**
     * @brief SETTINGS rules: stream 0 only, ACK flag only, length 0 for ACK or a multiple of 6.
     * @throws error::http::ConnectionError if off stream 0, bad flags, or a bad ACK/payload length.
     */
    void validate_settings() const
    {
        // SETTINGS is always connection-level, never tied to a specific stream.
        if (m_stream_id != 0) {
            throw error::http::ConnectionError(
                error::http::Http2ErrorCode::PROTOCOL_ERROR,
                "SETTINGS not on stream 0"
            );
        }
        // Only ACK is a legal flag here.
        if ((m_flags & ~types::Flags::ACK) != 0) {
            throw error::http::ConnectionError(
                error::http::Http2ErrorCode::PROTOCOL_ERROR,
                "Invalid flags for SETTINGS"
            );
        }

        // ACK carries no payload at all; a real settings frame must be a whole number of
        // 6-byte (id + value) pairs.
        if ((m_flags & types::Flags::ACK) != 0) {
            if (m_length != 0) {
                throw error::http::ConnectionError(
                    error::http::Http2ErrorCode::FRAME_SIZE_ERROR,
                    "SETTINGS ACK with payload"
                );
            }
        } else if (m_length % 6 != 0) {
            throw error::http::ConnectionError(
                error::http::Http2ErrorCode::FRAME_SIZE_ERROR,
                "SETTINGS size mismatch"
            );
        }
    }

    /**
     * @brief PUSH_PROMISE rules, role-split: a RECEIVER always rejects; a SENDER checks the rest.
     * @throws error::http::ConnectionError unconditionally if `Role` is RECEIVER.
     * @throws error::http::ConnectionError for SENDER with stream 0 or unexpected flags.
     */
    void validate_push_promise() const
    {
        if constexpr (Role == types::FrameRole::RECEIVER) {
            // A receiver (server) MUST treat receipt of PUSH_PROMISE as a connection error
            throw error::http::ConnectionError(
                error::http::Http2ErrorCode::PROTOCOL_ERROR,
                "PUSH_PROMISE received by server"
            );
        } else {
            // Sender validation for server PUSH_PROMISE
            if (m_stream_id == 0) {
                throw error::http::ConnectionError(
                    error::http::Http2ErrorCode::PROTOCOL_ERROR,
                    "PUSH_PROMISE on stream 0"
                );
            }
            if ((m_flags & ~(types::Flags::END_HEADERS | types::Flags::PADDED)) != 0) {
                throw error::http::ConnectionError(
                    error::http::Http2ErrorCode::PROTOCOL_ERROR,
                    "Invalid flags for PUSH_PROMISE",
                    m_stream_id
                );
            }
        }
    }

    /**
     * @brief PING rules: stream 0 only, ACK flag only, exactly 8 payload bytes.
     * @throws error::http::ConnectionError if off stream 0, bad flags, or length isn't 8.
     */
    void validate_ping() const
    {
        // Connection-level frame, no stream id.
        if (m_stream_id != 0) {
            throw error::http::ConnectionError(
                error::http::Http2ErrorCode::PROTOCOL_ERROR,
                "PING not on stream 0"
            );
        }
        // Only ACK is legal, same rule as SETTINGS.
        if ((m_flags & ~types::Flags::ACK) != 0) {
            throw error::http::ConnectionError(
                error::http::Http2ErrorCode::PROTOCOL_ERROR,
                "Invalid flags for PING"
            );
        }
        // Fixed 8-byte opaque payload, no exceptions either direction.
        if (m_length != 8) {
            throw error::http::ConnectionError(
                error::http::Http2ErrorCode::FRAME_SIZE_ERROR,
                "PING length must be 8"
            );
        }
    }

    /**
     * @brief GOAWAY rules: stream 0 only, zero flags, at least 8 payload bytes.
     * @note Debug data past the first 8 bytes is optional, hence "at least".
     * @throws error::http::ConnectionError if off stream 0, flags nonzero, or length under 8.
     */
    void validate_goaway() const
    {
        // Connection-level, no stream id.
        if (m_stream_id != 0) {
            throw error::http::ConnectionError(
                error::http::Http2ErrorCode::PROTOCOL_ERROR,
                "GOAWAY not on stream 0"
            );
        }
        if (m_flags != 0) {
            throw error::http::ConnectionError(
                error::http::Http2ErrorCode::PROTOCOL_ERROR,
                "GOAWAY flags must be 0"
            );
        }
        // At least 8 bytes (last-stream-id + error code); optional debug data can push it higher.
        if (m_length < 8) {
            throw error::http::ConnectionError(
                error::http::Http2ErrorCode::FRAME_SIZE_ERROR,
                "GOAWAY length < 8"
            );
        }
    }

    /**
     * @brief WINDOW_UPDATE rules: zero flags, exactly 4 payload bytes; stream 0 is legal.
     * @note A connection-level error reports `MAX_CONNECTED_STREAMS` as the last stream id.
     * @throws error::http::ConnectionError if flags are nonzero or length isn't 4.
     */
    void validate_window_update() const
    {
        // No stream-id-zero rejection here — WINDOW_UPDATE is legal at both connection and
        // stream level, so only flags/length get validated.
        if (m_flags != 0) {
            // Stream 0 has no "offending stream" to name, so fall back to the max possible id
            // instead of 0 — keeps downstream GOAWAY handling from misreading it.
            auto stream_id = m_stream_id == 0 ? MAX_CONNECTED_STREAMS : m_stream_id;
            throw error::http::ConnectionError(
                error::http::Http2ErrorCode::PROTOCOL_ERROR,
                "WINDOW_UPDATE flags must be 0",
                stream_id
            );
        }
        if (m_length != 4) {
            auto stream_id = m_stream_id == 0 ? MAX_CONNECTED_STREAMS : m_stream_id;
            throw error::http::ConnectionError(
                error::http::Http2ErrorCode::FRAME_SIZE_ERROR,
                "WINDOW_UPDATE length != 4",
                stream_id
            );
        }
    }

    /**
     * @brief CONTINUATION rules: never stream 0, END_HEADERS is the only legal flag.
     * @throws error::http::ConnectionError if the stream id is 0 or flags are unexpected.
     */
    void validate_continuation() const
    {
        // Always belongs to the stream whose HEADERS block it's continuing.
        if (m_stream_id == 0) {
            throw error::http::ConnectionError(
                error::http::Http2ErrorCode::PROTOCOL_ERROR,
                "CONTINUATION on stream 0"
            );
        }
        // Only END_HEADERS applies here — END_STREAM/PADDED/PRIORITY belong to the HEADERS
        // frame that started the block, not its continuations.
        if ((m_flags & ~types::Flags::END_HEADERS) != 0) {
            throw error::http::ConnectionError(
                error::http::Http2ErrorCode::PROTOCOL_ERROR,
                "Invalid flags for CONTINUATION",
                m_stream_id
            );
        }
    }

    telemetry::TelemetryRef m_telemetry;
    std::uint32_t m_length;
    types::FrameType m_type;
    std::uint8_t m_flags;
    std::uint32_t m_stream_id;
};

} // namespace io::layer::http2

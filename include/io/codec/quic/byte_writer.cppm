module;
#include <cassert>
#include <cstdint>
#include <cstring>
export module io_quic:byte_writer;

import std;
import :types_base;
import :quic_varint;

namespace quic {
export class ByteWriter
{
public:
    /**
     * @brief Wraps a write cursor around `buf` at offset 0.
     * @warning `buf` must outlive this writer.
     * @param buf the backing bytes to write into.
     */
    explicit ByteWriter(std::span<std::byte> buf) noexcept :
        m_buf(buf)
    {
    }

    /** @brief Bytes written so far. @return the write cursor's offset. */
    [[nodiscard]] std::size_t written() const noexcept
    {
        return m_pos;
    }

    /**
     * @brief How much buffer space is left.
     * @return byte count from the cursor to the end.
     */
    [[nodiscard]] std::size_t remaining() const noexcept
    {
        return m_buf.size() - m_pos;
    }

    /**
     * @brief Writes one byte and advances the cursor.
     * @param value the byte to write.
     * @return true if there was room, false (no-op) if the buffer is full.
     */
    bool write_u8(std::uint8_t value) noexcept
    {
        // No room for even one byte — no-op, false back.
        if (remaining() < 1) {
            return false;
        }
        m_buf[m_pos++] = static_cast<std::byte>(
            value
        ); // FIXME(clang-tidy): unchecked operator[], consider .at()
        return true;
    }

    /**
     * @brief Encodes `value` as a QUIC varint and writes it, advancing the cursor.
     * @param value the value to varint-encode.
     * @return true if there was room for the encoded length, false (no-op) otherwise.
     */
    bool write_varint(VarInt value) noexcept
    {
        // Work out the encoded width first so the room check can happen before any bytes move.
        std::size_t encoded_len = QuicVarInt::len(value);
        if (remaining() < encoded_len) {
            return false;
        }
        QuicVarInt::encode(m_buf.data() + m_pos, value);
        m_pos += encoded_len;
        return true;
    }

    /**
     * @brief Copies raw bytes in and advances the cursor past them.
     * @param data the bytes to write.
     * @return true if all of `data` fit, false (no-op) otherwise.
     */
    bool write_bytes(std::span<const std::byte> data) noexcept
    {
        // All-or-nothing — either every byte of `data` fits, or nothing gets written.
        if (remaining() < data.size()) {
            return false;
        }
        std::memcpy(m_buf.data() + m_pos, data.data(), data.size());
        m_pos += data.size();
        return true;
    }

    /**
     * @brief Reserves `count` writable bytes and advances past them, for filling in place.
     * @param count how many bytes to reserve.
     * @return a span over the reserved bytes, or an empty span if fewer than `count` remain.
     */
    [[nodiscard]] std::span<std::byte> reserve(std::size_t count) noexcept
    {
        // Same shape as read_bytes() but on the write side — carve out the span, move the cursor
        // past it, and let the caller fill it in directly.
        if (remaining() < count) {
            return {};
        }
        auto sliced = m_buf.subspan(m_pos, count);
        m_pos += count;
        return sliced;
    }

    /**
     * @brief Everything written so far, from buffer start to cursor.
     * @return the written span.
     */
    [[nodiscard]] std::span<std::byte> written_span() noexcept
    {
        return m_buf.first(m_pos);
    }

private:
    std::span<std::byte> m_buf;
    std::size_t m_pos{0};
};

} // namespace quic

module;
#include <cassert>
#include <cstdint>
#include <cstring>
export module io_quic:byte_reader;

import std;
import :types_base;
import :quic_varint;

namespace quic {
export class ByteReader
{
public:
    /**
     * @brief Wraps a read-only cursor around `buf` at offset 0; no copy.
     * @warning `buf` must outlive this reader.
     * @param buf the backing bytes to read from.
     */
    explicit ByteReader(std::span<const std::byte> buf) noexcept :
        m_buf(buf)
    {
    }

    /**
     * @brief Whether the cursor has run off the end.
     * @return true if nothing is left to read.
     */
    [[nodiscard]] bool empty() const noexcept
    {
        return m_pos >= m_buf.size();
    }

    /**
     * @brief How many bytes are still unread.
     * @return byte count from the cursor to the buffer's end.
     */
    [[nodiscard]] std::size_t remaining() const noexcept
    {
        return m_buf.size() - m_pos;
    }

    /** @brief Current read position. @return the cursor offset into the buffer. */
    [[nodiscard]] std::size_t pos() const noexcept
    {
        return m_pos;
    }

    /**
     * @brief Peeks the next byte without consuming it.
     * @param out receives the peeked byte on success, untouched otherwise.
     * @return true if a byte was available, false if the buffer is empty.
     */
    [[nodiscard]] bool peek_u8(std::uint8_t& out) const noexcept
    {
        if (empty()) {
            return false;
        }
        out = static_cast<std::uint8_t>(
            m_buf[m_pos]
        ); // FIXME(clang-tidy): unchecked operator[], consider .at()
        return true;
    }

    /**
     * @brief Reads one byte and advances the cursor.
     * @param out receives the consumed byte on success, untouched otherwise.
     * @return true if a byte was available, false if the buffer is empty.
     */
    bool read_u8(std::uint8_t& out) noexcept
    {
        if (empty()) {
            return false;
        }
        out = static_cast<std::uint8_t>(
            m_buf[m_pos++]
        ); // FIXME(clang-tidy): unchecked operator[], consider .at()
        return true;
    }

    /**
     * @brief Decodes a QUIC varint at the cursor and advances past it.
     * @param out receives the decoded value on success, untouched otherwise.
     * @return true on a full varint, false if the buffer cut off mid-value.
     */
    bool read_varint(VarInt& out) noexcept
    {
        // Delegate the actual decode, then only commit the cursor/output on a real hit —
        // decoded_len == 0 means varint_decode hit its own "invalid/truncated" sentinel.
        auto [val, decoded_len] = QuicVarInt::decode(m_buf.data() + m_pos, remaining());
        if (decoded_len == 0) {
            return false;
        }
        out = val;
        m_pos += decoded_len;
        return true;
    }

    /**
     * @brief Slices off the next `count` bytes and advances past them.
     * @warning An empty return also means "not enough bytes"; check `remaining()` first.
     * @param count how many bytes to take.
     * @return a span over the sliced bytes, or an empty span if fewer than `count` remain.
     */
    [[nodiscard]] std::span<const std::byte> read_bytes(std::size_t count) noexcept
    {
        // Not enough left to satisfy the request — empty span, cursor untouched.
        if (remaining() < count) {
            return {};
        }
        // Slice the span and advance the cursor past it.
        auto sliced = m_buf.subspan(m_pos, count);
        m_pos += count;
        return sliced;
    }

    /**
     * @brief Advances past `count` bytes without reading them.
     * @param count how many bytes to skip.
     * @return true if there were `count` bytes left to skip, false (no-op) otherwise.
     */
    bool skip(std::size_t count) noexcept
    {
        // Guard first — no partial skips, either the whole `count` bytes are there or nothing
        // moves.
        if (remaining() < count) {
            return false;
        }
        m_pos += count;
        return true;
    }

    /**
     * @brief Everything from the cursor to the end, no consumption.
     * @return the tail span.
     */
    [[nodiscard]] std::span<const std::byte> rest() const noexcept
    {
        return m_buf.subspan(m_pos);
    }

private:
    std::span<const std::byte> m_buf;
    std::size_t m_pos{0};
};
} // namespace quic

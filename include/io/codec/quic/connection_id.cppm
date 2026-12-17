module;
#include <cassert>
#include <cstdint>
#include <cstring>
export module io_quic:connection_id;

import std;

namespace quic {
export constexpr std::size_t CID_MAX_LEN = 20;
export constexpr std::size_t CID_DEFAULT_LEN = 8;

export class ConnectionId
{
public:
    std::uint8_t
        data[CID_MAX_LEN]{}; // NOLINT(readability-identifier-naming) — renaming to m_data would
                             // break the public-field access in crypto.cppm (cid.data)
    std::uint8_t len{0}; // NOLINT(readability-identifier-naming) — renaming to m_len would break
                         // the public-field access in crypto.cppm (cid.len)

    /** @brief Builds an empty CID: zero length, fill it in later. */
    ConnectionId() = default;

    /**
     * @brief Copies raw CID bytes in off the wire.
     * @warning An oversize span only trips an `assert`, so release builds hit UB.
     * @param bytes the raw connection-id bytes from a QUIC packet header.
     */
    explicit ConnectionId(std::span<const std::uint8_t> bytes) noexcept :
        len(static_cast<std::uint8_t>(bytes.size()))
    {
        assert(bytes.size() <= CID_MAX_LEN);
        // Copy the raw bytes into the fixed-size backing array; length was set above.
        std::memcpy(data, bytes.data(), len); // FIXME(clang-tidy): array-to-pointer decay
    }

    /**
     * @brief Byte-for-byte equality, length included.
     * @param other the CID to compare against.
     * @return true if both CIDs have the same length and the same bytes.
     */
    [[nodiscard]] bool operator==(const ConnectionId& other) const noexcept
    {
        return len == other.len &&
               std::memcmp(data, other.data, len) == 0; // FIXME(clang-tidy): array-to-pointer decay
    }

    /** @brief Read-only view over the active `len` bytes. @return span over the CID data. */
    [[nodiscard]] std::span<const std::uint8_t> view() const noexcept
    {
        return {data, len};
    } // FIXME(clang-tidy): array-to-pointer decay

    /**
     * @brief Hex-encodes this CID into a caller-owned buffer, no allocation.
     * @warning Needs at least `len * 2` bytes; nothing is checked and no null terminator is added.
     * @param out destination buffer for the hex digits.
     */
    void hex_into(char* out) const noexcept
    {
        static constexpr char HEX_DIGITS[] = "0123456789abcdef";
        // Two hex digits per byte — high nibble first, low nibble second.
        for (std::uint8_t i = 0; i < len; ++i) {
            const std::size_t OFFSET = static_cast<std::size_t>(i) * 2;
            out[OFFSET] = HEX_DIGITS[data[i] >> 4]; // FIXME(clang-tidy): non-constant array index
            out[OFFSET + 1] =
                HEX_DIGITS[data[i] & 0xF]; // FIXME(clang-tidy): non-constant array index
        }
    }

    /**
     * @brief Hex-encodes this CID into a fresh string.
     * @return lowercase hex string, `len * 2` chars.
     */
    [[nodiscard]] std::string hex() const
    {
        std::string result(static_cast<std::size_t>(len) * 2, '\0');
        hex_into(result.data());
        return result;
    }
};
} // namespace quic

export template<>
class std::hash<quic::ConnectionId>
{
public:
    /**
     * @brief FNV-1a hash over the CID's active bytes, for use in unordered containers.
     * @param cid the connection id to hash.
     * @return the FNV-1a digest of `cid`'s bytes.
     */
    std::size_t operator()(const quic::ConnectionId& cid) const noexcept
    {
        // Standard FNV-1a: start from the offset basis, XOR-then-multiply one byte at a time.
        std::size_t digest = 14'695'981'039'346'656'037ULL;
        for (std::uint8_t i = 0; i < cid.len; ++i) {
            digest = (digest ^ cid.data[i]) *
                     1'099'511'628'211ULL; // FIXME(clang-tidy): non-constant array index
        }
        return digest;
    }
};

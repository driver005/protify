export module io_base_compressions:shared_types;

import std;
import :shared_consts;
import error;

export namespace io::shared_codec {

enum class IndexCalculation : std::uint8_t
{
    Q_PACK,
    H_PACK
};

class SearchResult
{
public:
    static constexpr std::size_t NPOS = std::numeric_limits<std::size_t>::max();

    // Default constructor (initializes to NPOS)
    /** @brief Builds a not-found result, index `NPOS`. */
    constexpr SearchResult() noexcept :
        m_value(NPOS)
    {
    }

    // Main constructor to replace sr_make
    /**
     * @brief Packs an index and the match flags into one word.
     * @param idx table index this result points at.
     * @param is_static true when the entry lives in the static table.
     * @param is_full true for a full name+value match, false for name-only.
     */
    constexpr SearchResult(std::size_t idx, bool is_static = false, bool is_full = false) noexcept :
        m_value((is_static ? STATIC_BIT : 0) | (is_full ? FULL_BIT : 0) | (idx & INDEX_MASK))
    {
    }

    // Static helper for "Not Found"
    /** @brief Returns a not-found result. */
    static constexpr SearchResult none() noexcept
    {
        return {};
    }

    // Status checks
    /**
     * @brief Reports whether this result is a hit.
     * @return true unless the index is `NPOS`.
     */
    [[nodiscard]] constexpr bool found() const noexcept
    {
        return m_value != NPOS;
    }

    /**
     * @brief Reports the static-table flag.
     * @return true for a hit in the static table.
     */
    [[nodiscard]] constexpr bool is_static() const noexcept
    {
        return ((m_value & STATIC_BIT) != 0U) && m_value != NPOS;
    }

    /**
     * @brief Reports the full-match flag.
     * @return true for a full name+value match.
     */
    [[nodiscard]] constexpr bool is_full_match() const noexcept
    {
        return ((m_value & FULL_BIT) != 0U) && m_value != NPOS;
    }

    // Data retrieval
    /**
     * @brief Returns the packed table index with the flag bits masked off.
     * @warning No `found()` check; an unfound result yields `NPOS & INDEX_MASK`.
     * @return table index.
     */
    [[nodiscard]] constexpr std::size_t index() const noexcept
    {
        return m_value & INDEX_MASK;
    }

    // Optional: Implicit conversion to bool for easy "if (result)" checks
    /**
     * @brief Truthy when the lookup found something.
     * @return same as `found()`.
     */
    constexpr explicit operator bool() const noexcept
    {
        return found();
    }

private:
    static constexpr std::size_t STATIC_BIT = std::size_t{1} << ((sizeof(std::size_t) * 8) - 1);
    static constexpr std::size_t FULL_BIT = std::size_t{1} << ((sizeof(std::size_t) * 8) - 2);
    static constexpr std::size_t INDEX_MASK = ~(STATIC_BIT | FULL_BIT);

    std::size_t m_value;
};

template<std::unsigned_integral UInt = std::uint32_t>
class DecodeIntResult
{
public:
    /**
     * @brief Bundles a decoded integer with its prefix metadata and byte count.
     * @param value decoded integer.
     * @param prefix_bits representation bits above the prefix; valid when `PrefixOffset > 0`.
     * @param consumed bytes the decode used, or 0 when the caller tracks position itself.
     */
    DecodeIntResult(UInt value, std::uint8_t prefix_bits, std::size_t consumed = 0) :
        m_value{value},
        m_prefix_bits{prefix_bits},
        m_consumed{consumed}
    {
    }

    /** @brief Trivial destructor; only plain values are owned. */
    ~DecodeIntResult() = default;
    /** @brief Trivially copyable; plain value types only. */
    DecodeIntResult(const DecodeIntResult&) = default;
    /** @brief Trivially copy-assignable; plain value types only. */
    DecodeIntResult& operator=(const DecodeIntResult&) = default;
    /** @brief Trivially movable; plain value types only. */
    DecodeIntResult(DecodeIntResult&&) noexcept = default;
    /** @brief Trivially move-assignable; plain value types only. */
    DecodeIntResult& operator=(DecodeIntResult&&) noexcept = default;

    /** @brief Returns the decoded integer. */
    [[nodiscard]] constexpr UInt value() const noexcept
    {
        return m_value;
    }

    /** @brief Returns bytes consumed, or 0 when position is tracked externally. */
    [[nodiscard]] constexpr std::size_t consumed() const noexcept
    {
        return m_consumed;
    }

    /**
     * @brief Reports the HPACK never-indexed bit.
     * @return true when set.
     */
    [[nodiscard]] constexpr bool is_never_indexed() const noexcept
    {
        return (m_prefix_bits & 0x02) != 0;
    }

    /**
     * @brief Reports the static-table metadata bit.
     * @return true when set.
     */
    [[nodiscard]] constexpr bool is_static() const noexcept
    {
        return (m_prefix_bits & 0x01) != 0;
    }

private:
    UInt m_value;
    std::uint8_t m_prefix_bits;
    std::size_t m_consumed;
};

template<int W>
concept DecodeWidth = W > 0 && (W & (W - 1)) == 0 && 8 % W == 0;

template<typename T>
concept CastableToUint8 =
    std::convertible_to<T, std::uint8_t> ||
    (std::is_enum_v<T> && std::same_as<std::underlying_type_t<T>, std::uint8_t>);

//   The first byte of every wire representation carries a fixed bit
//   pattern in its high bits that identifies which representation type
//   follows.  This function checks those patterns in priority order
//   exactly as the RFC specifies:
//
//   bit 7 = 1              → Indexed Field          (§6.1)   1xxxxxxx
//   bits 7-6 = 01          → Literal + Indexing     (§6.2.1) 01xxxxxx
//   bits 7-5 = 001         → Table Size Update      (§6.3)   001xxxxx
//   bits 7-4 = 0001        → Literal Never Indexed  (§6.2.3) 0001xxxx
//   anything else (0000xx) → Literal Without Index  (§6.2.2) 0000xxxx
//
//   Checks are done from most-specific to least-specific so that
//   overlapping masks never mis-classify a byte.
enum class PrefixHelper : std::uint8_t
{
    /* --- HPACK (HTTP/2) Specific --- */
    HPACK_INDEXED_FIELD = 0x80,             // 1....... (N=7)
    HPACK_LITERAL_WITH_INDEXING = 0x40,     // 01...... (N=6)
    HPACK_DYNAMIC_TABLE_SIZE_UPDATE = 0x20, // 001..... (N=5)
    HPACK_LITERAL_NEVER_INDEXED = 0x10,     // 0001.... (N=4)
    HPACK_LITERAL_WITHOUT_INDEXING = 0x00,  // 0000.... (N=4)

    /* --- QPACK (HTTP/3) Request Stream --- */
    QPACK_INDEXED_FIELD = 0x80,           // 1....... (N=7)
    QPACK_INDEXED_NAME = 0x40,            // 01...... (N=6)
    QPACK_NEW_FIELD = 0x20,               // 001..... (N=5)
    QPACK_POST_BASE_INDEXED_FIELD = 0x01, // 0001.... (N=4)
    QPACK_POST_BASE_INDEXED_NAME = 0x00,  // 0000.... (N=4)

    /* --- QPACK (HTTP/3) Encoder Stream --- */
    QPACK_INSERT_INDEXED_NAME = 0x80,       // 1....... (N=7)
    QPACK_INSERT_LITERAL_NAME = 0x40,       // 01...... (N=6)
    QPACK_DUPLICATE = 0x00,                 // 000..... (N=5)
    QPACK_DYNAMIC_TABLE_SIZE_UPDATE = 0x20, // 001..... (N=5)

    /* --- QPACK (HTTP/3) Decoder Stream --- */
    QPACK_DEC_ACK = 0x80,                    // 1....... (N=7)
    QPACK_DEC_STREAM_CANCELLATION = 0x40,    // 01...... (N=6)
    QPACK_DEC_INSERT_COUNT_INCREMENT = 0x00, // 00...... (N=6)

    /* --- Shared String Constants --- */
    HUFFMAN_ENABLED = 0x80, // 1.......
    HUFFMAN_DISABLED = 0x00 // 0.......
};

struct PrefixDetector
{
    [[nodiscard]] static PrefixHelper hpack(std::uint8_t byte);
    [[nodiscard]] static PrefixHelper qpack_stream(std::uint8_t byte);
    [[nodiscard]] static PrefixHelper qpack_encoder(std::uint8_t byte);
    [[nodiscard]] static PrefixHelper qpack_decoder(std::uint8_t byte);
};

[[nodiscard]] PrefixHelper PrefixDetector::hpack(std::uint8_t byte)
{
    // Most-specific mask first (bit 7 alone), down to least-specific (bits 7-4) — matches the
    // priority order laid out in the comment block above, otherwise a byte with multiple high
    // bits set would mis-classify against a looser mask.
    if ((byte & std::to_underlying(PrefixHelper::HPACK_INDEXED_FIELD)) != 0) {
        return PrefixHelper::HPACK_INDEXED_FIELD;
    }
    if ((byte & std::to_underlying(PrefixHelper::HPACK_LITERAL_WITH_INDEXING)) != 0) {
        return PrefixHelper::HPACK_LITERAL_WITH_INDEXING;
    }
    if ((byte & std::to_underlying(PrefixHelper::HPACK_DYNAMIC_TABLE_SIZE_UPDATE)) != 0) {
        return PrefixHelper::HPACK_DYNAMIC_TABLE_SIZE_UPDATE;
    }
    if ((byte & std::to_underlying(PrefixHelper::HPACK_LITERAL_NEVER_INDEXED)) != 0) {
        return PrefixHelper::HPACK_LITERAL_NEVER_INDEXED;
    }
    // Nothing else matched — the 0000xxxx pattern by elimination.
    return PrefixHelper::HPACK_LITERAL_WITHOUT_INDEXING;
}

[[nodiscard]] PrefixHelper PrefixDetector::qpack_stream(std::uint8_t byte)
{
    // Same most-specific-first priority order as the HPACK detector, just against the QPACK
    // request-stream representation set.
    if ((byte & std::to_underlying(PrefixHelper::QPACK_INDEXED_FIELD)) != 0) {
        return PrefixHelper::QPACK_INDEXED_FIELD;
    }
    if ((byte & std::to_underlying(PrefixHelper::QPACK_INDEXED_NAME)) != 0) {
        return PrefixHelper::QPACK_INDEXED_NAME;
    }
    if ((byte & std::to_underlying(PrefixHelper::QPACK_NEW_FIELD)) != 0) {
        return PrefixHelper::QPACK_NEW_FIELD;
    }
    if ((byte & std::to_underlying(PrefixHelper::QPACK_POST_BASE_INDEXED_FIELD)) != 0) {
        return PrefixHelper::QPACK_POST_BASE_INDEXED_FIELD;
    }
    if ((byte & std::to_underlying(PrefixHelper::QPACK_POST_BASE_INDEXED_FIELD)) != 0) {
        return PrefixHelper::QPACK_POST_BASE_INDEXED_NAME;
    }

    // Nothing matched at all — unlike the HPACK version there's no catch-all bucket here, so an
    // unrecognized pattern is treated as hostile/malformed input.
    throw error::http::DecodeError("Invalid first byte for HPACK representation");
}

[[nodiscard]] PrefixHelper PrefixDetector::qpack_encoder(std::uint8_t byte)
{
    // Priority-ordered mask checks for the QPACK encoder-stream instruction set.
    if ((byte & std::to_underlying(PrefixHelper::QPACK_INSERT_LITERAL_NAME)) != 0) {
        return PrefixHelper::QPACK_INSERT_LITERAL_NAME;
    }
    if ((byte & std::to_underlying(PrefixHelper::QPACK_INSERT_LITERAL_NAME)) != 0) {
        return PrefixHelper::QPACK_INSERT_LITERAL_NAME;
    }
    if ((byte & std::to_underlying(PrefixHelper::QPACK_DUPLICATE)) != 0) {
        return PrefixHelper::QPACK_DUPLICATE;
    }
    if ((byte & std::to_underlying(PrefixHelper::QPACK_DYNAMIC_TABLE_SIZE_UPDATE)) != 0) {
        return PrefixHelper::QPACK_DYNAMIC_TABLE_SIZE_UPDATE;
    }

    // No pattern matched — malformed/hostile input on the wire, hard failure.
    throw error::http::DecodeError("Invalid first byte for HPACK representation");
}

[[nodiscard]] PrefixHelper PrefixDetector::qpack_decoder(std::uint8_t byte)
{
    // Priority-ordered mask checks for the QPACK decoder-stream instruction set.
    if ((byte & std::to_underlying(PrefixHelper::QPACK_DEC_ACK)) != 0) {
        return PrefixHelper::QPACK_DEC_ACK;
    }
    if ((byte & std::to_underlying(PrefixHelper::QPACK_DEC_STREAM_CANCELLATION)) != 0) {
        return PrefixHelper::QPACK_DEC_STREAM_CANCELLATION;
    }
    if ((byte & std::to_underlying(PrefixHelper::QPACK_DEC_INSERT_COUNT_INCREMENT)) != 0) {
        return PrefixHelper::QPACK_DEC_INSERT_COUNT_INCREMENT;
    }

    // No pattern matched — malformed/hostile input on the wire, hard failure.
    throw error::http::DecodeError("Invalid first byte for HPACK representation");
}

// Operator overloads for PrefixHelper
constexpr std::uint8_t operator|(PrefixHelper lhs, std::uint8_t rhs)
{
    return static_cast<std::uint8_t>(lhs) | rhs;
}

constexpr std::uint8_t operator|(std::uint8_t lhs, PrefixHelper rhs)
{
    return lhs | static_cast<std::uint8_t>(rhs);
}

constexpr std::uint8_t operator|(PrefixHelper lhs, PrefixHelper rhs)
{
    return static_cast<std::uint8_t>(lhs) | static_cast<std::uint8_t>(rhs);
}

constexpr PrefixHelper& operator|=(PrefixHelper& lhs, std::uint8_t rhs)
{
    lhs = static_cast<PrefixHelper>(static_cast<std::uint8_t>(lhs) | rhs);
    return lhs;
}

constexpr std::uint8_t operator&(PrefixHelper lhs, std::uint8_t rhs)
{
    return static_cast<std::uint8_t>(lhs) & rhs;
}

constexpr std::uint8_t operator&(std::uint8_t lhs, PrefixHelper rhs)
{
    return lhs & static_cast<std::uint8_t>(rhs);
}

} // namespace io::shared_codec

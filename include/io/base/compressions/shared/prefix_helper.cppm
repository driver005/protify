export module io_base_compressions:prefix_helper;

import std;

export namespace io::shared_codec {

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

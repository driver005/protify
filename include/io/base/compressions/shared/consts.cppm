export module io_base_compressions:shared_consts;

import std;
export namespace io::shared_codec {

constexpr std::size_t PRIME = 31;

constexpr std::size_t ENTRY_OVERHEAD = 32;

constexpr std::size_t DEFAULT_MAX_TABLE_SIZE = 4'096;

// On 64-bit SIZE_MAX = 0xFFFF'FFFF'FFFF'FFFF — same sentinel trick, two tag bits stolen from
// the top, index lives in the remaining 62 bits.
constexpr std::size_t SIZE_MAX = 0xFF'FF'FF'FF'FF'FF'FF'FF;

} // namespace io::shared_codec


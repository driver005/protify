export module io_base_compressions:hpack_consts;

import std;
#ifdef CONGELADO_TEST
import boost.ut;
#endif

export namespace io::codec::hpack {

constexpr std::size_t ENTRY_OVERHEAD = 32;

constexpr std::size_t DEFAULT_MAX_TABLE_SIZE = 4'096;

constexpr std::size_t STATIC_TABLE_SIZE = 61;

} // namespace io::codec::hpack

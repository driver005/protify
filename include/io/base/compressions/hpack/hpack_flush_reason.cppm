module;
#include <cassert>
#include <iterator>
#include <print>
#include <ranges>
export module io_base_compressions:hpack_flush_reason;

export import :hpack_types;
export import :hpack_table;

import interfaces;
import :shared;
import :shared_endian;
import interfaces;


export namespace io::codec::hpack {

enum class HpackFlushReason : bool
{
    OVERFLOW,
    END
};

} // namespace io::codec::hpack

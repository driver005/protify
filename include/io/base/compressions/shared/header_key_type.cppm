export module io_base_compressions:header_key_type;

import std;
import hashmap;
import interfaces;
import :shared_types;
import :shared_consts;


export namespace io::shared_codec::table {

enum class HeaderKeyType : bool
{
    NAME_ONLY = false,
    FULL_MATCH = true
};


} // namespace io::shared_codec::table

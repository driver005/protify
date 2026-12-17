export module io_base_compressions:table_overloaded;

import std;
import hashmap;
import interfaces;
import :shared_types;
import :shared_consts;


export namespace io::shared_codec::table {

template<typename... Ts>
class Overloaded : public Ts...
{
public:
    using Ts::operator()...;
};

} // namespace io::shared_codec::table

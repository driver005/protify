export module io_base_compressions:qpack_map;

import std;
import hashmap;
import interfaces;
import :shared_types;
import :shared_consts;


import :header_key;
import :header_equal;
import :header_hasher;
export namespace io::shared_codec::table {

template<typename T>
concept StaticHeaderTable = requires(T table) {
    { std::size(table) } -> std::convertible_to<std::size_t>;
    requires std::same_as<
        std::decay_t<decltype(table[0])>,
        std::shared_ptr<interfaces::io::HeaderField<true>>>;
};

using QpackMap = hashmap::swiss::SwissHashMap<HeaderKey, std::size_t, HeaderHasher, HeaderEqual>;

} // namespace io::shared_codec::table

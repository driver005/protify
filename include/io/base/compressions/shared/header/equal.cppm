export module io_base_compressions:header_equal;

import std;
import hashmap;
import interfaces;
import :shared_types;
import :shared_consts;


import :header_key;
import :header_key_type;
export namespace io::shared_codec::table {

class HeaderEqual
{
public:
    using is_transparent = void;

    /**
     * @brief Compares two keys via `operator==`.
     * @param lhs left key.
     * @param rhs right key.
     * @return true when equal.
     */
    bool operator()(const HeaderKey& lhs, const HeaderKey& rhs) const noexcept
    {
        return lhs == rhs;
    }

    /**
     * @brief Heterogeneous lookup against a raw name triple.
     * @param key stored key.
     * @param name raw name to compare.
     * @param value raw value to compare.
     * @param type match mode to compare.
     * @return true on a match.
     */
    bool operator()(
        const HeaderKey& key,
        std::string_view name,
        std::string_view value,
        HeaderKeyType type
    ) const noexcept
    {
        return key.is_equal(name, value, type);
    }

    /**
     * @brief Heterogeneous lookup against a raw token triple.
     * @param key stored key.
     * @param token raw token to compare.
     * @param value raw value to compare.
     * @param type match mode to compare.
     * @return true on a match.
     */
    bool operator()(
        const HeaderKey& key,
        interfaces::io::types::Token token,
        std::string_view value,
        HeaderKeyType type
    ) const noexcept
    {
        return key.is_equal(token, value, type);
    }
};

} // namespace io::shared_codec::table

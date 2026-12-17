export module io_base_compressions:header_hasher;

import std;
import hashmap;
import interfaces;
import :shared_types;
import :shared_consts;


import :header_key;
import :header_key_type;
export namespace io::shared_codec::table {

class HeaderHasher
{
public:
    using is_transparent = void;

    /**
     * @brief Hashes a key, dispatching on its name alternative.
     * @param key key to hash.
     * @return combined hash of name, type, and value.
     */
    // Same std::get_if-based dispatch rationale as HeaderKey::is_equal() above — avoids
    // std::visit's internal throwing fallback rather than just asserting it unreachable.
    std::size_t operator()(const HeaderKey& key) const noexcept
    {
        const auto NAME = key.get_name();
        if (const auto* token = std::get_if<interfaces::io::types::Token>(&NAME)) {
            return hash_impl(*token, key.get_value(), key.get_type());
        }
        return hash_impl(*std::get_if<std::string_view>(&NAME), key.get_value(), key.get_type());
    }

    /**
     * @brief Hashes a raw name triple; matches `HeaderKey`'s own hash.
     * @param name header name.
     * @param value header value.
     * @param type match mode.
     * @return combined hash.
     */
    std::size_t
    operator()(std::string_view name, std::string_view value, HeaderKeyType type) const noexcept
    {
        return hash_impl(name, value, type);
    }

    /**
     * @brief Hashes a raw token triple; matches the string overload's hash.
     * @param token header token.
     * @param value header value.
     * @param type match mode.
     * @return combined hash.
     */
    std::size_t operator()(
        interfaces::io::types::Token token,
        std::string_view value,
        HeaderKeyType type
    ) const noexcept
    {
        return hash_impl(token, value, type);
    }

private:
    // Helper: Combines bits using the Golden Ratio to prevent collisions
    /**
     * @brief Mixes `value` into `seed` with the golden-ratio constant.
     * @param seed running hash, updated in place.
     * @param value component hash to fold in.
     */
    void hash_combine(std::size_t& seed, std::size_t value) const noexcept
    {
        seed ^= value + 0x9E'37'79'B9 + (seed << 6) + (seed >> 2);
    }

    /**
     * @brief Hashes name, type, and value for `FULL_MATCH` keys.
     * @param name header name.
     * @param value header value.
     * @param type match mode.
     * @return combined hash.
     */
    [[nodiscard]] std::size_t
    hash_impl(std::string_view name, std::string_view value, HeaderKeyType type) const noexcept
    {
        // Name always contributes; value only folds in for FULL_MATCH so NAME_ONLY keys don't
        // pay for a value hash they don't use. Well-known names are hashed through their Token
        // so a string-keyed lookup matches a Token-keyed table entry (and vice versa) — the
        // heterogeneous hash overloads must agree with the stored key's hash.
        std::size_t hash = 0;
        if (const auto TOKEN = interfaces::io::types::TokenCodec::lookup(name); TOKEN.has_value()) {
            hash = std::hash<std::uint32_t>{}(std::to_underlying(*TOKEN));
        } else {
            hash = std::hash<std::string_view>{}(name);
        }
        if (type == HeaderKeyType::FULL_MATCH) {
            hash_combine(hash, std::hash<std::string_view>{}(value));
        }
        // Fold the type in too, so a NAME_ONLY and FULL_MATCH key with the same name never
        // collide with each other.
        hash_combine(hash, static_cast<std::size_t>(type));
        return hash;
    }

    /**
     * @brief Hashes a token, type, and value for `FULL_MATCH` keys.
     * @param token header token.
     * @param value header value.
     * @param type match mode.
     * @return combined hash.
     */
    [[nodiscard]] std::size_t hash_impl(
        interfaces::io::types::Token token,
        std::string_view value,
        HeaderKeyType type
    ) const noexcept
    {
        // Same shape as the string overload, just hashing the Token's underlying integer.
        std::size_t hash = std::hash<std::uint32_t>{}(std::to_underlying(token));
        if (type == HeaderKeyType::FULL_MATCH) {
            hash_combine(hash, std::hash<std::string_view>{}(value));
        }
        hash_combine(hash, static_cast<std::size_t>(type));
        return hash;
    }
};

} // namespace io::shared_codec::table

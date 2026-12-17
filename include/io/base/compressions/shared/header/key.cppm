export module io_base_compressions:header_key;

import std;
import hashmap;
import interfaces;
import :shared_types;
import :shared_consts;


import :header_key_type;
export namespace io::shared_codec::table {

class HeaderKey
{
public:
    /**
     * @brief Builds a key from a raw header name.
     * @param name header name; borrowed, so it must outlive the key.
     * @param value header value, used only for `FULL_MATCH`.
     * @param type match mode; `NAME_ONLY` ignores `value`.
     * @throws std::runtime_error if `name` is empty.
     */
    HeaderKey(
        std::string_view name,
        std::string_view value = {},
        HeaderKeyType type = HeaderKeyType::NAME_ONLY
    ) :
        m_name(name),
        m_value(value),
        m_type(type)
    {
        // Guard clause — an empty string-name key is never valid, straight throw.
        if (std::holds_alternative<std::string_view>(m_name) &&
            std::get<std::string_view>(m_name).empty()) {
            throw std::runtime_error("Header name cannot be empty");
        }
    }

    /**
     * @brief Builds a key from a well-known header token.
     * @param token interned header token.
     * @param value header value, used only for `FULL_MATCH`.
     * @param type match mode; `NAME_ONLY` ignores `value`.
     */
    HeaderKey(
        interfaces::io::types::Token token,
        std::string_view value = {},
        HeaderKeyType type = HeaderKeyType::NAME_ONLY
    ) :
        m_name(token),
        m_value(value),
        m_type(type)
    {
    }

    /**
     * @brief Compares keys for full equality.
     * @param other key to compare against.
     * @return true when both describe the same entry.
     */
    // Compares m_name via std::get_if instead of std::variant::operator== — libstdc++'s
    // variant::operator== goes through std::get<>() internally, which carries an unconditional
    // (defensive, unreachable-here) valueless_by_exception() check that throws; std::get_if has
    // no throwing path at all, so dispatching manually on index() + get_if sidesteps the escape
    // entirely instead of just asserting it away.
    bool operator==(const HeaderKey& other) const noexcept
    {
        if (m_name.index() != other.m_name.index()) {
            return false;
        }

        bool name_equal = false;
        if (const auto* lhs = std::get_if<interfaces::io::types::Token>(&m_name)) {
            name_equal = (*lhs == *std::get_if<interfaces::io::types::Token>(&other.m_name));
        } else if (const auto* lhs_view = std::get_if<std::string_view>(&m_name)) {
            name_equal = (*lhs_view == *std::get_if<std::string_view>(&other.m_name));
        }

        return name_equal && m_type == other.m_type &&
               (m_type == HeaderKeyType::NAME_ONLY || m_value == other.m_value);
    }

    /**
     * @brief Compares against a raw name/value/type triple, allocation-free.
     * @param name header name to compare.
     * @param value header value, checked only for `FULL_MATCH`.
     * @param type must match this key's type.
     * @return true when the triple matches.
     */
    // Dispatches on m_name via std::get_if rather than std::visit — libstdc++'s std::visit
    // lowers to a jump table with an unconditional (defensive, unreachable-here)
    // __throw_bad_variant_access fallback for the "no alternative matched" case; std::get_if
    // never throws, so manual index()-driven dispatch removes the throwing path outright.
    [[nodiscard]] bool
    is_equal(std::string_view name, std::string_view value, HeaderKeyType type) const noexcept
    {
        // Type mismatch is an instant false — no point comparing name/value at all.
        if (m_type != type) {
            return false;
        }

        // Dispatch on whichever variant alternative this key's name actually holds —
        // Token gets stringified for comparison, string_view compares directly.
        bool name_match = false;
        if (const auto* token = std::get_if<interfaces::io::types::Token>(&m_name)) {
            name_match = interfaces::io::types::TokenCodec::to_string(*token) == name;
        } else if (const auto* view = std::get_if<std::string_view>(&m_name)) {
            name_match = (*view == name);
        }

        if (!name_match) {
            return false;
        }
        // Name matched — for NAME_ONLY that's the whole answer, FULL_MATCH also needs the
        // value.
        return (m_type == HeaderKeyType::NAME_ONLY) || (m_value == value);
    }

    /**
     * @brief Compares against a token/value/type triple.
     * @param token header token to compare.
     * @param value header value, checked only for `FULL_MATCH`.
     * @param type must match this key's type.
     * @return true when the triple matches.
     */
    // Same std::get_if-based dispatch as the string_view overload of is_equal() above — see
    // that overload's comment for why this avoids std::visit's internal throwing fallback.
    [[nodiscard]] bool is_equal(
        interfaces::io::types::Token token,
        std::string_view value,
        HeaderKeyType type
    ) const noexcept
    {
        // Same shape as the string_view overload — type mismatch bails immediately.
        if (m_type != type) {
            return false;
        }

        // Token-keyed sibling of the dispatch above: Token compares directly, string_view gets
        // the token stringified for comparison.
        bool name_match = false;
        if (const auto* stored_token = std::get_if<interfaces::io::types::Token>(&m_name)) {
            name_match = (*stored_token == token);
        } else if (const auto* view = std::get_if<std::string_view>(&m_name)) {
            name_match = (*view == interfaces::io::types::TokenCodec::to_string(token));
        }

        if (!name_match) {
            return false;
        }

        return (m_type == HeaderKeyType::NAME_ONLY) || (m_value == value);
    }

    /**
     * @brief Returns the stored name variant.
     * @return a `Token` or a `string_view`.
     */
    [[nodiscard]] constexpr std::variant<interfaces::io::types::Token, std::string_view>
    get_name() const noexcept
    {
        return m_name;
    }

    /**
     * @brief Returns the stored value.
     * @return value; meaningful only for `FULL_MATCH`.
     */
    [[nodiscard]] constexpr std::string_view get_value() const noexcept
    {
        return m_value;
    }

    /**
     * @brief Returns the match mode.
     * @return this key's `HeaderKeyType`.
     */
    [[nodiscard]] constexpr HeaderKeyType get_type() const noexcept
    {
        return m_type;
    }

private:
    std::variant<interfaces::io::types::Token, std::string_view> m_name;
    std::string_view m_value;
    HeaderKeyType m_type;
};

} // namespace io::shared_codec::table

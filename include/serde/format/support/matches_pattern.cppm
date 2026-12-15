module;

#include <regex>

export module serde:support_matches_pattern;

import std;

export namespace serde::support {

/**
 * @brief `pattern` rule: string-like values must fully match the configured regex.
 * @note Non-string fields pass; a malformed pattern fails validation, never throws.
 */
template<class V>
[[nodiscard]] bool matches_pattern(std::string_view pattern, const V& value)
{
    if constexpr (requires { value.has_value(); }) {
        if (!value.has_value()) {
            return true;
        }
        return matches_pattern(pattern, *value);
    } else if constexpr (std::convertible_to<V, std::string_view>) {
        if (pattern.empty()) {
            return true;
        }
        try {
            const std::regex expression{std::string{pattern}, std::regex::ECMAScript};
            return std::regex_match(std::string{std::string_view{value}}, expression);
        } catch (const std::regex_error&) {
            return false;
        }
    } else {
        (void)pattern;
        (void)value;
        return true;
    }
}

} // namespace serde::support

module;

export module serde:support_is_empty;

import std;

export namespace serde::support {

/** @brief `non_empty` rule: containers/optionals must hold something; scalars pass. */
template<class V>
[[nodiscard]] constexpr bool is_empty(const V& value)
{
    if constexpr (requires { value.empty(); }) {
        return value.empty();
    } else if constexpr (requires { value.has_value(); }) {
        return !value.has_value();
    } else {
        (void)value;
        return false;
    }
}

} // namespace serde::support

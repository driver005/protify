module;

export module serde:support_is_present;

import std;

export namespace serde::support {

/** @brief `required` rule: optionals must be engaged, pointers non-null, others pass. */
template<class V>
[[nodiscard]] constexpr bool is_present(const V& value)
{
    if constexpr (requires { value.has_value(); }) {
        return value.has_value();
    } else if constexpr (std::is_pointer_v<V>) {
        return value != nullptr;
    } else {
        (void)value;
        return true;
    }
}

} // namespace serde::support

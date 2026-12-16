module;

export module serde:support_definitions;

import std;

export namespace serde::support {

/** @brief Validation rules for one field value type. */
template<class V>
struct ValueRules
{
    /** @brief `required` rule: optionals must be engaged, pointers non-null, others pass. */
    [[nodiscard]] static constexpr bool present(const V& value)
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

    /** @brief `non_empty` rule: containers/optionals must hold something; scalars pass. */
    [[nodiscard]] static constexpr bool empty(const V& value)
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
};

} // namespace serde::support

module;

export module serde:support_field_value;

import std;

export namespace serde::support {

/** @brief Unwraps optional/container/pointer element types to the reflected value type. */
template<class V>
struct FieldValue
{
    using type = std::remove_cvref_t<V>;
};

template<class V>
    requires requires { typename std::remove_cvref_t<V>::value_type; }
struct FieldValue<V>
{
    using type = typename FieldValue<typename std::remove_cvref_t<V>::value_type>::type;
};

template<class V>
    requires(!requires { typename std::remove_cvref_t<V>::value_type; }) &&
            requires { typename std::remove_cvref_t<V>::element_type; }
struct FieldValue<V>
{
    using type = typename FieldValue<typename std::remove_cvref_t<V>::element_type>::type;
};

} // namespace serde::support

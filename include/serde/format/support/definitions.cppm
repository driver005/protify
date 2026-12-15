module;

export module serde:support_definitions;

import std;
import serde_core;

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

/** @brief Counts single-valued and multi-valued references from `Side` to `Other`. */
template<class Side, class Other>
struct FieldCounts
{
    /** @brief Tests whether a field references `Other` as single or many-valued. */
    template<class Field, bool WantMany>
    [[nodiscard]] static consteval bool matches()
    {
        using value_type = typename Field::ValueType;
        using inner_type = typename FieldValue<value_type>::type;
        constexpr bool is_other = std::same_as<std::remove_cvref_t<inner_type>, Other>;
        constexpr bool is_many = std::ranges::range<value_type> &&
                                 !std::same_as<std::remove_cvref_t<value_type>, std::string>;
        return is_other && (is_many == WantMany);
    }

    /** @brief Counts matching fields with the requested cardinality. */
    template<bool WantMany>
    [[nodiscard]] static consteval std::size_t count()
    {
        using fields_type = decltype(serde::Serializable<Side>::fields());
        return []<std::size_t... I>(std::index_sequence<I...>)
        {
            return (
                std::size_t{0} + ... +
                (matches<std::tuple_element_t<I, fields_type>, WantMany>() ? std::size_t{1}
                                                                           : std::size_t{0})
            );
        }(std::make_index_sequence<std::tuple_size_v<fields_type>>{});
    }

    static constexpr std::size_t single = count<false>();
    static constexpr std::size_t many = count<true>();
};

/** @brief Builds the tuple of field value types for `Fields`. */
template<class Fields>
struct FieldTypes
{
private:
    template<std::size_t... I>
    static auto build(std::index_sequence<I...>)
        -> std::tuple<typename std::tuple_element_t<I, Fields>::ValueType...>;

public:
    using type = decltype(build(std::make_index_sequence<std::tuple_size_v<Fields>>{}));
};

} // namespace serde::support

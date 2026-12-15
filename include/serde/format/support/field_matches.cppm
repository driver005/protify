module;

export module serde:support_field_matches;

import std;
import :support_field_value;

export namespace serde::support {

/** @brief Tests whether a field references `Other` as single or many-valued. */
template<class Field, class Other, bool WantMany>
[[nodiscard]] consteval bool field_matches()
{
    using value_type = typename Field::ValueType;
    using inner_type = typename FieldValue<value_type>::type;
    constexpr bool is_other = std::same_as<std::remove_cvref_t<inner_type>, Other>;
    constexpr bool is_many = std::ranges::range<value_type> &&
                             !std::same_as<std::remove_cvref_t<value_type>, std::string>;
    return is_other && (is_many == WantMany);
}

} // namespace serde::support

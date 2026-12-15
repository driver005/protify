module;

export module serde:support_field_counts;

import std;
import serde_core;
import :support_field_matches;

export namespace serde::support {

/** @brief Counts single-valued and multi-valued references from `Side` to `Other`. */
template<class Side, class Other>
struct FieldCounts
{
    template<bool WantMany>
    [[nodiscard]] static consteval std::size_t count()
    {
        using fields_type = decltype(serde::Serializable<Side>::fields());
        return []<std::size_t... I>(std::index_sequence<I...>)
        {
            return (
                std::size_t{0} + ... +
                (field_matches<std::tuple_element_t<I, fields_type>, Other, WantMany>()
                     ? std::size_t{1}
                     : std::size_t{0})
            );
        }(std::make_index_sequence<std::tuple_size_v<fields_type>>{});
    }

    static constexpr std::size_t single = count<false>();
    static constexpr std::size_t many = count<true>();
};

} // namespace serde::support

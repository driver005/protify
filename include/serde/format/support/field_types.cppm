module;

export module serde:support_field_types;

import std;

export namespace serde::support {

/** @brief Builds the tuple of field value types for `Fields`. */
template<class Fields, std::size_t... I>
auto field_types_of(std::index_sequence<I...>)
    -> std::tuple<typename std::tuple_element_t<I, Fields>::ValueType...>;

} // namespace serde::support

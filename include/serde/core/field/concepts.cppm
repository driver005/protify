module;

export module serde_core:field_concepts;

import std;
import :field_serializable;

export namespace serde {

// IAnyFormat: a format class declares a content_type (usable in template packs).
// IFormat<F,T>: full wire-format contract — encode T → string, decode string → T.

template<typename F>
concept IAnyFormat = requires {
    { F::content_type } -> std::convertible_to<std::string_view>;
};

template<typename F, typename T>
concept IFormat =
    IAnyFormat<F> && ISerializable<T> && requires(const T& value, std::string_view data) {
        { F::encode(value) } -> std::same_as<std::string>;
        { F::decode(data) } -> std::same_as<std::expected<T, std::string>>;
    };

template<typename F, typename T>
concept ICacheHelper = IConnectable<T> && requires(const T& value, std::string_view pk_value) {
    { F::pk_string(value) } -> std::same_as<std::string>;
    { F::cache_key(value) } -> std::same_as<std::string>;
    { F::template cache_key<T>(pk_value) } -> std::same_as<std::string>;
    { F::cache_value(value) } -> std::same_as<std::string>;
};

template<typename F, typename T>
concept ISqlBuilder = IConnectable<T> && requires(
                                             const T& value,
                                             std::string_view key,
                                             std::span<const std::string> keys,
                                             std::span<const T> values
                                         ) {
    { F::template build_create_sql<T>() } -> std::same_as<std::string>;
    { F::template build_select_sql<T>(key) } -> std::same_as<std::string>;
    { F::template build_select_many_sql<T>(keys) } -> std::same_as<std::string>;
    { F::template build_select_all_sql<T>() } -> std::same_as<std::string>;
    { F::template build_insert_sql<T>(value) } -> std::same_as<std::string>;
    { F::template build_insert_many_sql<T>(values) } -> std::same_as<std::string>;
    { F::template build_update_sql<T>(value) } -> std::same_as<std::string>;
    { F::template build_upsert_sql<T>(value) } -> std::same_as<std::string>;
    { F::template build_delete_sql<T>(key) } -> std::same_as<std::string>;
    { F::template build_delete_many_sql<T>(keys) } -> std::same_as<std::string>;
};

} // namespace serde

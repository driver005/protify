module;

#define UUID_SYSTEM_GENERATOR
#include <rfl.hpp>
#include <uuid.h>

export module serde_core:field;

import std;
import interfaces;
import :metadata;

export namespace serde {
/** @brief True for descriptors backed by a public data-member pointer. */
template<typename Fd>
concept IDataFieldDesc = requires {
    Fd::member;
    typename Fd::ValueType;
};

/** @brief Either legacy getter/setter FieldDesc or data-member DataFieldDesc. */
template<typename Fd>
concept IFieldDescriptor = requires {
    Fd::name;
    Fd::options;
    Fd::normalize;
    typename Fd::ClassType;
    typename Fd::ValueType;
} && (IDataFieldDesc<Fd> || requires {
                               Fd::getter;
                               Fd::setter;
                           });

/** @brief Reads (and normalizes) a field through either descriptor kind. */
struct FieldAccess
{
    template<IFieldDescriptor Fd, typename T>
    [[nodiscard]] static constexpr decltype(auto) value(const T& object);
    template<IFieldDescriptor Fd, typename T, typename V>
    static constexpr void set(T& object, V&& value);
};

template<IFieldDescriptor Fd, typename T>
[[nodiscard]] constexpr decltype(auto) FieldAccess::value(const T& object)
{
    if constexpr (IDataFieldDesc<Fd>) {
        return Fd::normalize(object.*Fd::member);
    } else {
        return Fd::normalize((object.*Fd::getter)());
    }
}

/** @brief Writes a field through either descriptor kind. */
template<IFieldDescriptor Fd, typename T, typename V>
constexpr void FieldAccess::set(T& object, V&& value)
{
    if constexpr (IDataFieldDesc<Fd>) {
        object.*Fd::member = std::forward<V>(value);
    } else {
        (object.*Fd::setter)(std::forward<V>(value));
    }
}

// ─── Serializable<T> + concepts ───────────────────────────────────────────────

template<typename T>
class Serializable;

/** @brief Serialization source for any model declaring field_metadata() and table_name(). */
template<typename T>
class Serializable
{
public:
    [[nodiscard]] static constexpr auto fields()
        requires requires { T::field_metadata(); }
    {
        return MetadataBuilder::generated_fields<T>();
    }

    [[nodiscard]] static constexpr std::string_view table_name()
        requires requires { T::table_name(); }
    {
        return T::table_name();
    }
};

template<typename T>
concept ISerializable = requires {
    { Serializable<T>::fields() };
};

template<typename T>
concept IConnectable = ISerializable<T> && requires {
    { Serializable<T>::table_name() } -> std::convertible_to<std::string_view>;
};

// ─── Format concepts ──────────────────────────────────────────────────────────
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

// ─── Generic value-kind classification / field-reflection helpers ────────────
//
// Deliberately not SQL-specific: ValueKindRules::of<VT>()/ModelInfo::pk_column_name<T>() just
// classify a reflected field's C++ type into a generic tag and find a type's PK field name — any
// consumer needing that (SQL codegen, or anything else) reaches for these, not a
// dialect-flavored string. Mapping a ValueKind to an actual column-type string (e.g.
// Postgres's "TEXT"/"BIGINT"/"JSONB") is a dialect's own opinion, not serde's.

enum class ValueKind : std::uint8_t
{
    STRING,
    BOOLEAN,
    INT64,
    UINT64,
    INT32,
    UINT32,
    DOUBLE,
    FLOAT,
    TIMESTAMP,
    UUID,
    OTHER
};

/** @brief Maps a dialect type name to a generic value kind using a plugin mapping. */
[[nodiscard]] inline std::optional<ValueKind> to_value_kind(
    std::string_view type_name,
    std::span<const interfaces::TypeMappingRule> mapping
) noexcept
{
    for (const auto& rule: mapping) {
        if (rule.type_name == type_name) {
            return static_cast<ValueKind>(rule.kind);
        }
    }
    return std::nullopt;
}

/** @brief Maps a generic value kind to a dialect type name using a plugin mapping. */
[[nodiscard]] inline std::string_view
from_value_kind(ValueKind kind, std::span<const interfaces::TypeMappingRule> mapping) noexcept
{
    for (const auto& rule: mapping) {
        if (rule.kind == static_cast<std::uint8_t>(kind)) {
            return rule.type_name;
        }
    }
    return {};
}

/**
 * @brief Classifies a reflected field's C++ value type into a generic kind tag.
 * @tparam VT the field's declared value type.
 * @warning Unmatched types fall through to `ValueKind::OTHER` with no compile error.
 * @return the value's generic kind.
 */
struct ValueKindRules
{
    template<typename VT>
    static constexpr ValueKind of();

private:
    template<typename VT>
    static constexpr ValueKind of_inner();
};

template<typename VT>
constexpr ValueKind ValueKindRules::of()
{
    if constexpr (requires { typename VT::value_type; }) {
        using V = typename VT::value_type;
        if constexpr (std::same_as<VT, std::optional<V>>) {
            return of<V>();
        } else {
            return of_inner<VT>();
        }
    } else {
        return of_inner<VT>();
    }
}

template<typename VT>
constexpr ValueKind ValueKindRules::of_inner()
{
    if constexpr (std::same_as<VT, std::string> || std::is_enum_v<VT>) {
        return ValueKind::STRING;
    } else if constexpr (std::same_as<VT, bool>) {
        return ValueKind::BOOLEAN;
    } else if constexpr (std::same_as<VT, std::chrono::system_clock::time_point>) {
        return ValueKind::TIMESTAMP;
    } else if constexpr (std::same_as<VT, std::int64_t>) {
        return ValueKind::INT64;
    } else if constexpr (std::same_as<VT, std::uint64_t>) {
        return ValueKind::UINT64;
    } else if constexpr (std::same_as<VT, std::int32_t>) {
        return ValueKind::INT32;
    } else if constexpr (std::same_as<VT, std::uint32_t>) {
        return ValueKind::UINT32;
    } else if constexpr (std::same_as<VT, double>) {
        return ValueKind::DOUBLE;
    } else if constexpr (std::same_as<VT, float>) {
        return ValueKind::FLOAT;
    } else if constexpr (std::same_as<VT, uuids::uuid>) {
        return ValueKind::UUID;
    } else {
        return ValueKind::OTHER;
    }
}

/**
 * @brief Finds the column name of `T`'s primary-key field by scanning reflected fields.
 * @tparam T the connectable type whose PK field is being looked up.
 * @warning Without a field marked `primary_key`, this silently returns an empty `string_view`.
 * @return the primary key's field name, or empty if none is marked.
 */
struct ModelInfo
{
    template<IConnectable T>
    static std::string_view pk_column_name();
};

template<IConnectable T>
std::string_view ModelInfo::pk_column_name()
{
    std::string_view result;
    // Fold over every reflected field looking for the one flagged primary_key — linear
    // scan wearing a fold-expression trenchcoat.
    std::apply(
        [&](auto... fields)
        {
            ((fields.options.m_db.m_primary_key ? (result = fields.name.string_view())
                                                : std::string_view{}),
             ...);
        },
        Serializable<T>::fields()
    );
    return result;
}

// ─── Cache / SQL concepts ─────────────────────────────────────────────────────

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

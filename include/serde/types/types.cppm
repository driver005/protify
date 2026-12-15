module;

#include <uuid.h>

export module serde_types;

import std;
import interfaces;

export namespace serde {

/** @brief One loaded serde format and its plugin-provided metadata. */
struct SerdeFormatEntry
{
    interfaces::ISerdeFormat* plugin{nullptr};
    std::span<const interfaces::TypeMappingRule> mapping{};
    void* data{nullptr};
};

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

/** @brief Classifies a reflected field C++ type into a generic value kind. */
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

/** @brief Generic column description crossing the plugin boundary. */
struct SqlColumnDesc
{
    std::string name{};
    std::uint8_t kind{0};
    bool primary_key{false};
    bool nullable{true};
    bool unique{false};
    bool skip_update{false};
    std::string ref_table{};
    std::string ref_column{};
};

/** @brief Generic query options crossing the plugin boundary. */
struct SqlQueryOptions
{
    std::vector<std::string> joins{};
    std::vector<std::string> where_conditions{};
    std::vector<std::pair<std::string, bool>> order_by_clauses{};
    std::optional<std::size_t> limit{};
};

/** @brief Generic SQL request the dialect plugin turns into SQL text. */
struct SqlRequest
{
    std::string op{};
    std::string table_name{};
    std::vector<SqlColumnDesc> columns{};
    std::string pk_column{};
    std::string key{};
    std::vector<std::string> keys{};
    std::string json_payload{};
    std::string json_array_payload{};
    std::vector<std::string> set_columns{};
    std::vector<std::string> update_columns{};
    SqlQueryOptions options{};
};

} // namespace serde

module;

#include <uuid.h>

export module serde_types;

import std;
import interfaces;

export namespace serde {

/** @brief Cardinality relation between two serializable models. */
enum class Relation
{
    none,
    one_to_one,
    one_to_many,
    many_to_one,
    many_to_many,
};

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

/** @brief A value kind paired with the plugin mapping needed to name it. */
using ValueKindName = std::tuple<ValueKind, std::span<const interfaces::TypeMappingRule>>;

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

enum class AppErrorKind : std::uint8_t
{
    EMPTY_REQUEST,
    INVALID_JSON,
    NOT_FOUND,
    UNAUTHORIZED,
    FORBIDDEN,
    INTERNAL,

    ALREADY_EXISTS,
    PRECONDITION_FAILED,
    INVALID_REQUEST,
    INTERNAL_ERROR,
    DUPLICATE_REQUEST,
    CONNECTOR_ERROR,
    VALIDATION_FAILED,
    RATE_LIMITED,
    TIMEOUT,
};

/** @brief HTTP status for an error kind. */
[[nodiscard]] inline interfaces::io::types::Status to_status(AppErrorKind kind) noexcept
{
    using interfaces::io::types::Status;

    switch (kind) {
        case AppErrorKind::EMPTY_REQUEST:
            return Status::BAD_REQUEST;
        case AppErrorKind::INVALID_JSON:
            return Status::BAD_REQUEST;
        case AppErrorKind::NOT_FOUND:
            return Status::NOT_FOUND;
        case AppErrorKind::UNAUTHORIZED:
            return Status::UNAUTHORIZED;
        case AppErrorKind::FORBIDDEN:
            return Status::FORBIDDEN;
        case AppErrorKind::INTERNAL:
            return Status::INTERNAL_SERVER_ERROR;
        case AppErrorKind::ALREADY_EXISTS:
            return Status::CONFLICT;
        case AppErrorKind::PRECONDITION_FAILED:
            return Status::CONFLICT;
        case AppErrorKind::INVALID_REQUEST:
            return Status::BAD_REQUEST;
        case AppErrorKind::INTERNAL_ERROR:
            return Status::INTERNAL_SERVER_ERROR;
        case AppErrorKind::DUPLICATE_REQUEST:
            return Status::CONFLICT;
        case AppErrorKind::CONNECTOR_ERROR:
            return Status::BAD_GATEWAY;
        case AppErrorKind::VALIDATION_FAILED:
            return Status::UNPROCESSABLE_CONTENT;
        case AppErrorKind::RATE_LIMITED:
            return Status::TOO_MANY_REQUESTS;
        case AppErrorKind::TIMEOUT:
            return Status::GATEWAY_TIMEOUT;
    }
    return Status::INTERNAL_SERVER_ERROR;
}

} // namespace serde

template<>
struct std::formatter<serde::ValueKindName, char> : std::formatter<std::string_view, char>
{
    template<typename Context>
    auto format(const serde::ValueKindName& value, Context& ctx) const
    {
        const auto& [kind, mapping] = value;
        for (const auto& rule: mapping) {
            if (rule.kind == static_cast<std::uint8_t>(kind)) {
                return std::formatter<std::string_view, char>::format(rule.type_name, ctx);
            }
        }
        return std::formatter<std::string_view, char>::format(std::string_view{}, ctx);
    }
};

template<>
struct std::formatter<serde::AppErrorKind, char> : std::formatter<std::string_view, char>
{
    template<typename Context>
    auto format(serde::AppErrorKind kind, Context& ctx) const
    {
        std::string_view name = "INTERNAL";
        switch (kind) {
            case serde::AppErrorKind::EMPTY_REQUEST:
                name = "EMPTY_REQUEST";
                break;
            case serde::AppErrorKind::INVALID_JSON:
                name = "INVALID_JSON";
                break;
            case serde::AppErrorKind::NOT_FOUND:
                name = "NOT_FOUND";
                break;
            case serde::AppErrorKind::UNAUTHORIZED:
                name = "UNAUTHORIZED";
                break;
            case serde::AppErrorKind::FORBIDDEN:
                name = "FORBIDDEN";
                break;
            case serde::AppErrorKind::INTERNAL:
                name = "INTERNAL";
                break;
            case serde::AppErrorKind::ALREADY_EXISTS:
                name = "ALREADY_EXISTS";
                break;
            case serde::AppErrorKind::PRECONDITION_FAILED:
                name = "PRECONDITION_FAILED";
                break;
            case serde::AppErrorKind::INVALID_REQUEST:
                name = "INVALID_REQUEST";
                break;
            case serde::AppErrorKind::INTERNAL_ERROR:
                name = "INTERNAL_ERROR";
                break;
            case serde::AppErrorKind::DUPLICATE_REQUEST:
                name = "DUPLICATE_REQUEST";
                break;
            case serde::AppErrorKind::CONNECTOR_ERROR:
                name = "CONNECTOR_ERROR";
                break;
            case serde::AppErrorKind::VALIDATION_FAILED:
                name = "VALIDATION_FAILED";
                break;
            case serde::AppErrorKind::RATE_LIMITED:
                name = "RATE_LIMITED";
                break;
            case serde::AppErrorKind::TIMEOUT:
                name = "TIMEOUT";
                break;
        }
        return std::formatter<std::string_view, char>::format(name, ctx);
    }
};

export namespace error {

/** @brief Typed operation error data; serializes to `{"error":KIND,"message":TEXT}`. */
class AppError
{
public:
    void set_kind(serde::AppErrorKind value)
    {
        kind = std::move(value);
    }

    [[nodiscard]] const serde::AppErrorKind& get_kind() const noexcept
    {
        return kind;
    }

    void set_kind_name(std::string value)
    {
        kind_name = std::move(value);
    }

    [[nodiscard]] const std::string& get_kind_name() const noexcept
    {
        return kind_name;
    }

    void set_message(std::string value)
    {
        message = std::move(value);
    }

    [[nodiscard]] const std::string& get_message() const noexcept
    {
        return message;
    }

    [[nodiscard]] interfaces::io::types::Status get_status() const noexcept
    {
        return serde::to_status(kind);
    }

    serde::AppErrorKind kind{serde::AppErrorKind::INTERNAL};
    std::string kind_name{};
    std::string message{};
};

/** @brief Builds `AppError` instances as a stateless functor. */
class AppErrorBuilder
{
public:
    [[nodiscard]] AppError operator()(serde::AppErrorKind kind, std::string message) const
    {
        AppError error;
        error.set_kind(kind);
        error.set_kind_name(std::format("{}", kind));
        error.set_message(std::move(message));
        return error;
    }
};

} // namespace error

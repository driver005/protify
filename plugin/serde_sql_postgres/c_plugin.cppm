module;

#include <congelado/cpp_plugin.hpp>
#include <rfl.hpp>
#include <rfl/from_generic.hpp>

export module serde_sql_postgres_plugin;

import std;
import interfaces;

namespace {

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

struct SqlQueryOptions
{
    std::vector<std::string> joins{};
    std::vector<std::string> where_conditions{};
    std::vector<std::pair<std::string, bool>> order_by_clauses{};
    std::optional<std::size_t> limit{};
};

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

inline constexpr std::array<interfaces::TypeMappingRule, 11> POSTGRES_MAPPING{{
    {static_cast<std::uint8_t>(ValueKind::STRING), "TEXT"},
    {static_cast<std::uint8_t>(ValueKind::BOOLEAN), "BOOLEAN"},
    {static_cast<std::uint8_t>(ValueKind::INT64), "BIGINT"},
    {static_cast<std::uint8_t>(ValueKind::UINT64), "BIGINT"},
    {static_cast<std::uint8_t>(ValueKind::INT32), "INTEGER"},
    {static_cast<std::uint8_t>(ValueKind::UINT32), "INTEGER"},
    {static_cast<std::uint8_t>(ValueKind::DOUBLE), "DOUBLE PRECISION"},
    {static_cast<std::uint8_t>(ValueKind::FLOAT), "REAL"},
    {static_cast<std::uint8_t>(ValueKind::TIMESTAMP), "BIGINT"},
    {static_cast<std::uint8_t>(ValueKind::UUID), "UUID"},
    {static_cast<std::uint8_t>(ValueKind::OTHER), "JSONB"},
}};

[[nodiscard]] std::string_view postgres_type(std::uint8_t kind) noexcept
{
    for (const auto& rule: POSTGRES_MAPPING) {
        if (rule.kind == kind) {
            return rule.type_name;
        }
    }
    return "JSONB";
}

[[nodiscard]] std::string quoted_list(const std::vector<std::string>& values)
{
    std::string list;
    for (std::size_t i = 0; i < values.size(); ++i) {
        if (i > 0) {
            list += ',';
        }
        list += std::format("'{}'", values[i]);
    }
    return list;
}

[[nodiscard]] std::vector<std::string> update_columns(const SqlRequest& request)
{
    if (!request.update_columns.empty()) {
        return request.update_columns;
    }

    std::vector<std::string> columns;
    for (const auto& column: request.columns) {
        if (!column.primary_key && !column.skip_update) {
            columns.push_back(column.name);
        }
    }
    return columns;
}

[[nodiscard]] std::string build_inner_query(const SqlRequest& request)
{
    std::string inner = std::format("SELECT {}.* FROM {}", request.table_name, request.table_name);

    for (const auto& join: request.options.joins) {
        inner += " " + join;
    }

    bool first_where = true;
    for (const auto& condition: request.options.where_conditions) {
        inner += first_where ? " WHERE " : " AND ";
        inner += condition;
        first_where = false;
    }

    bool first_order = true;
    for (const auto& [column, ascending]: request.options.order_by_clauses) {
        inner += first_order ? " ORDER BY " : ", ";
        inner += column;
        inner += ascending ? " ASC" : " DESC";
        first_order = false;
    }

    if (request.options.limit) {
        inner += std::format(" LIMIT {}", *request.options.limit);
    }

    return inner;
}

[[nodiscard]] std::string build_create_sql(const SqlRequest& request)
{
    std::string columns;

    for (std::size_t i = 0; i < request.columns.size(); ++i) {
        const auto& column = request.columns[i];

        if (i > 0) {
            columns += ", ";
        }

        columns += column.name;
        columns += ' ';
        columns += postgres_type(column.kind);

        if (column.primary_key) {
            columns += " PRIMARY KEY";
        } else if (!column.nullable) {
            columns += " NOT NULL";
        }

        if (column.unique && !column.primary_key) {
            columns += " UNIQUE";
        }

        if (!column.ref_table.empty()) {
            columns += std::format(" REFERENCES {}({})", column.ref_table, column.ref_column);
        }
    }

    return std::format("CREATE TABLE IF NOT EXISTS {} ({})", request.table_name, columns);
}

[[nodiscard]] std::string build_select_sql(const SqlRequest& request)
{
    return std::format(
        "SELECT row_to_json(row) FROM (SELECT * FROM {} WHERE {} = '{}') row",
        request.table_name,
        request.pk_column,
        request.key
    );
}

[[nodiscard]] std::string build_select_many_sql(const SqlRequest& request)
{
    return std::format(
        "SELECT json_agg(row_to_json(row)) FROM (SELECT * FROM {} WHERE {} IN ({})) row",
        request.table_name,
        request.pk_column,
        quoted_list(request.keys)
    );
}

[[nodiscard]] std::string build_select_all_sql(const SqlRequest& request)
{
    return std::format("SELECT json_agg(row_to_json(row)) FROM {} row", request.table_name);
}

[[nodiscard]] std::string build_insert_sql(const SqlRequest& request)
{
    return std::format(
        "INSERT INTO {} SELECT * FROM json_populate_record(NULL::{}, '{}')",
        request.table_name,
        request.table_name,
        request.json_payload
    );
}

[[nodiscard]] std::string build_insert_many_sql(const SqlRequest& request)
{
    return std::format(
        "INSERT INTO {} SELECT * FROM json_populate_recordset(NULL::{}, '{}')",
        request.table_name,
        request.table_name,
        request.json_array_payload
    );
}

[[nodiscard]] std::string build_update_sql(const SqlRequest& request)
{
    std::string set_list;
    const auto COLUMNS = update_columns(request);

    for (std::size_t i = 0; i < COLUMNS.size(); ++i) {
        if (i > 0) {
            set_list += ", ";
        }
        set_list += std::format("{} = src.{}", COLUMNS[i], COLUMNS[i]);
    }

    return std::format(
        "UPDATE {} AS target SET {} FROM json_populate_record(NULL::{}, '{}') AS src "
        "WHERE target.{} = src.{}",
        request.table_name,
        set_list,
        request.table_name,
        request.json_payload,
        request.pk_column,
        request.pk_column
    );
}

[[nodiscard]] std::string build_upsert_sql(const SqlRequest& request)
{
    std::string update_list;
    const auto COLUMNS = update_columns(request);

    for (std::size_t i = 0; i < COLUMNS.size(); ++i) {
        if (i > 0) {
            update_list += ", ";
        }
        update_list += std::format("{} = EXCLUDED.{}", COLUMNS[i], COLUMNS[i]);
    }

    return std::format(
        "INSERT INTO {} SELECT * FROM json_populate_record(NULL::{}, '{}') "
        "ON CONFLICT ({}) DO UPDATE SET {}",
        request.table_name,
        request.table_name,
        request.json_payload,
        request.pk_column,
        update_list
    );
}

[[nodiscard]] std::string build_delete_sql(const SqlRequest& request)
{
    return std::format(
        "DELETE FROM {} WHERE {} = '{}'",
        request.table_name,
        request.pk_column,
        request.key
    );
}

[[nodiscard]] std::string build_delete_many_sql(const SqlRequest& request)
{
    return std::format(
        "DELETE FROM {} WHERE {} IN ({})",
        request.table_name,
        request.pk_column,
        quoted_list(request.keys)
    );
}

[[nodiscard]] std::string build_query_sql(const SqlRequest& request)
{
    return std::format(
        "SELECT json_agg(row_to_json(row)) FROM ({}) row",
        build_inner_query(request)
    );
}

[[nodiscard]] std::string build_query_first_sql(const SqlRequest& request)
{
    SqlRequest first = request;
    first.options.limit.reset();

    return std::format("SELECT row_to_json(row) FROM ({} LIMIT 1) row", build_inner_query(first));
}

[[nodiscard]] std::expected<std::string, std::string> build_sql(const SqlRequest& request)
{
    if (request.op == "create_table") {
        return build_create_sql(request);
    }
    if (request.op == "select") {
        return build_select_sql(request);
    }
    if (request.op == "select_many") {
        return build_select_many_sql(request);
    }
    if (request.op == "select_all") {
        return build_select_all_sql(request);
    }
    if (request.op == "insert") {
        return build_insert_sql(request);
    }
    if (request.op == "insert_many") {
        return build_insert_many_sql(request);
    }
    if (request.op == "update") {
        return build_update_sql(request);
    }
    if (request.op == "upsert") {
        return build_upsert_sql(request);
    }
    if (request.op == "delete") {
        return build_delete_sql(request);
    }
    if (request.op == "delete_many") {
        return build_delete_many_sql(request);
    }
    if (request.op == "query") {
        return build_query_sql(request);
    }
    if (request.op == "query_first") {
        return build_query_first_sql(request);
    }

    return std::unexpected{std::format("unknown SQL op '{}'", request.op)};
}

class SqlPostgresPlugin final : public plugin::CppPlugin, public interfaces::ISerdeFormat
{
public:
    static std::string_view plugin_name()
    {
        return "serde_sql_postgres";
    }

    static std::string_view plugin_version()
    {
        return "1.0.0";
    }

    static std::uint32_t plugin_capabilities()
    {
        return CONGELADO_CAP_SERDE;
    }

    std::string_view name() const override
    {
        return plugin_name();
    }

    std::string_view version() const override
    {
        return plugin_version();
    }

    std::uint32_t capabilities() const noexcept override
    {
        return plugin_capabilities();
    }

    [[nodiscard]] std::string_view content_type() const noexcept override
    {
        return "application/sql";
    }

    [[nodiscard]] std::string_view format_name() const noexcept override
    {
        return "sql_postgres";
    }

    [[nodiscard]] std::span<const interfaces::TypeMappingRule>
    type_mapping() const noexcept override
    {
        return POSTGRES_MAPPING;
    }

    [[nodiscard]] std::expected<std::string, std::string>
    encode(const rfl::Generic& value) const override
    {
        auto request = rfl::from_generic<SqlRequest>(value);
        if (!request) {
            return std::unexpected{std::string{request.error().what()}};
        }
        return build_sql(*request);
    }

    [[nodiscard]] std::expected<rfl::Generic, std::string> decode(std::string_view) const override
    {
        return std::unexpected{"sql_postgres is encode-only"};
    }

    std::int32_t call(
        std::uint32_t operation,
        const CongeladoValue* /*args*/,
        std::size_t /*arg_count*/,
        CongeladoValue* out
    ) override
    {
        if (operation != 0 || out == nullptr) {
            return -1;
        }
        out->tag = CONGELADO_VALUE_HANDLE;
        out->flags = 0;
        out->ptr = static_cast<interfaces::ISerdeFormat*>(this);
        return 0;
    }
};

} // namespace

CONGELADO_CPP_PLUGIN(SqlPostgresPlugin)

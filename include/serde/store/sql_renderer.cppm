module;

export module serde:store_sql_renderer;

import std;
import interfaces;
import serde_types;

export namespace serde {

/** @brief Renders generic `SqlRequest` values into SQL text for a dialect mapping. */
class SqlRenderer
{
public:
    SqlRenderer() noexcept = default;

    /** @brief Binds the renderer to a dialect's value-kind mapping. */
    explicit SqlRenderer(std::span<const interfaces::TypeMappingRule> mapping) noexcept :
        m_mapping(mapping)
    {
    }

    /** @brief Renders a `CREATE TABLE IF NOT EXISTS` statement. */
    [[nodiscard]] std::string create(const SqlRequest& request) const
    {
        std::string columns;
        for (std::size_t i = 0; i < request.columns.size(); ++i) {
            const auto& column = request.columns[i];
            if (i > 0) {
                columns += ", ";
            }
            columns += column.name;
            columns += ' ';
            columns +=
                std::format("{}", ValueKindName{static_cast<ValueKind>(column.kind), m_mapping});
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

    /** @brief Renders a single-row select by primary key. */
    [[nodiscard]] std::string select(const SqlRequest& request) const
    {
        return std::format(
            "SELECT row_to_json(row) FROM (SELECT * FROM {} WHERE {} = '{}') row",
            request.table_name,
            request.pk_column,
            request.key
        );
    }

    /** @brief Renders a select by many primary keys. */
    [[nodiscard]] std::string select_many(const SqlRequest& request) const
    {
        return std::format(
            "SELECT json_agg(row_to_json(row)) FROM (SELECT * FROM {} WHERE {} IN ({})) row",
            request.table_name,
            request.pk_column,
            quoted_list(request.keys)
        );
    }

    /** @brief Renders a select-all query. */
    [[nodiscard]] std::string select_all(const SqlRequest& request) const
    {
        return std::format("SELECT json_agg(row_to_json(row)) FROM {} row", request.table_name);
    }

    /** @brief Renders an insert from a JSON payload. */
    [[nodiscard]] std::string insert(const SqlRequest& request) const
    {
        return std::format(
            "INSERT INTO {} SELECT * FROM json_populate_record(NULL::{}, '{}')",
            request.table_name,
            request.table_name,
            request.json_payload
        );
    }

    /** @brief Renders a bulk insert from a JSON array payload. */
    [[nodiscard]] std::string insert_many(const SqlRequest& request) const
    {
        return std::format(
            "INSERT INTO {} SELECT * FROM json_populate_recordset(NULL::{}, '{}')",
            request.table_name,
            request.table_name,
            request.json_array_payload
        );
    }

    /** @brief Renders an update matched by primary key. */
    [[nodiscard]] std::string update(const SqlRequest& request) const
    {
        std::string set_list;
        const auto columns = update_columns(request);
        for (std::size_t i = 0; i < columns.size(); ++i) {
            if (i > 0) {
                set_list += ", ";
            }
            set_list += std::format("{} = src.{}", columns[i], columns[i]);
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

    /** @brief Renders an upsert matched by primary key. */
    [[nodiscard]] std::string upsert(const SqlRequest& request) const
    {
        std::string update_list;
        const auto columns = update_columns(request);
        for (std::size_t i = 0; i < columns.size(); ++i) {
            if (i > 0) {
                update_list += ", ";
            }
            update_list += std::format("{} = EXCLUDED.{}", columns[i], columns[i]);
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

    /** @brief Renders a delete matched by primary key. */
    [[nodiscard]] std::string remove(const SqlRequest& request) const
    {
        return std::format(
            "DELETE FROM {} WHERE {} = '{}'",
            request.table_name,
            request.pk_column,
            request.key
        );
    }

    /** @brief Renders a delete matching many primary keys. */
    [[nodiscard]] std::string remove_many(const SqlRequest& request) const
    {
        return std::format(
            "DELETE FROM {} WHERE {} IN ({})",
            request.table_name,
            request.pk_column,
            quoted_list(request.keys)
        );
    }

    /** @brief Renders a generic query from `SqlQueryOptions`. */
    [[nodiscard]] std::string query(const SqlRequest& request) const
    {
        return std::format("SELECT json_agg(row_to_json(row)) FROM ({}) row", inner_query(request));
    }

    /** @brief Renders the first row of a generic query. */
    [[nodiscard]] std::string query_first(const SqlRequest& request) const
    {
        return std::format("SELECT row_to_json(row) FROM ({} LIMIT 1) row", inner_query(request));
    }

private:
    /** @brief Formats values as a comma-separated SQL string list. */
    [[nodiscard]] std::string quoted_list(const std::vector<std::string>& values) const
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

    /** @brief Resolves the columns updated by UPDATE/UPSERT. */
    [[nodiscard]] std::vector<std::string> update_columns(const SqlRequest& request) const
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

    /** @brief Builds the inner `SELECT` for generic queries. */
    [[nodiscard]] std::string inner_query(const SqlRequest& request) const
    {
        std::string inner =
            std::format("SELECT {}.* FROM {}", request.table_name, request.table_name);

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

    std::span<const interfaces::TypeMappingRule> m_mapping{};
};

} // namespace serde

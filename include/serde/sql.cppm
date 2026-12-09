export module serde:sql;

import std;
import serde_core;
import serde_model;
import :serde_facade;

export namespace serde {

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

/** @brief Fluent query options for the generic SELECT path. */
class QueryOptions
{
public:
    QueryOptions& add_join(std::string join) noexcept
    {
        m_joins.push_back(std::move(join));
        return *this;
    }

    QueryOptions& add_where(std::string condition) noexcept
    {
        m_where.push_back(std::move(condition));
        return *this;
    }

    QueryOptions& add_order_by(std::string column, bool ascending = true) noexcept
    {
        m_order.push_back({std::move(column), ascending});
        return *this;
    }

    QueryOptions& set_limit(std::size_t limit) noexcept
    {
        m_limit = limit;
        return *this;
    }

    void clear_limit() noexcept
    {
        m_limit.reset();
    }

    [[nodiscard]] const std::vector<std::string>& get_joins() const noexcept
    {
        return m_joins;
    }

    [[nodiscard]] const std::vector<std::string>& get_where_conditions() const noexcept
    {
        return m_where;
    }

    [[nodiscard]] const std::vector<std::pair<std::string, bool>>&
    get_order_by_clauses() const noexcept
    {
        return m_order;
    }

    [[nodiscard]] const std::optional<std::size_t>& get_limit() const noexcept
    {
        return m_limit;
    }

private:
    std::vector<std::string> m_joins{};
    std::vector<std::string> m_where{};
    std::vector<std::pair<std::string, bool>> m_order{};
    std::optional<std::size_t> m_limit{};
};

/** @brief Postgres SQL text builder for reflected connectable models. */
class Sql
{
public:
    /** @brief Maps a generic value kind to a Postgres column type. */
    [[nodiscard]] static std::string_view postgres_type(std::uint8_t kind) noexcept
    {
        switch (static_cast<ValueKind>(kind)) {
            case ValueKind::STRING:
                return "TEXT";
            case ValueKind::BOOLEAN:
                return "BOOLEAN";
            case ValueKind::INT64:
            case ValueKind::UINT64:
            case ValueKind::TIMESTAMP:
                return "BIGINT";
            case ValueKind::INT32:
            case ValueKind::UINT32:
                return "INTEGER";
            case ValueKind::DOUBLE:
                return "DOUBLE PRECISION";
            case ValueKind::FLOAT:
                return "REAL";
            case ValueKind::UUID:
                return "UUID";
            case ValueKind::OTHER:
                return "JSONB";
        }
        return "JSONB";
    }

    /** @brief Builds the generic request shape for a model and operation. */
    template<IConnectable T>
    [[nodiscard]] static SqlRequest describe(std::string op)
    {
        SqlRequest request{};
        request.op = std::move(op);
        request.table_name = std::string{Serializable<T>::table_name()};
        request.pk_column = std::string{ModelInfo::pk_column_name<T>()};

        std::apply(
            [&](auto... fields)
            {
                (
                    [&]
                    {
                        using VT = typename decltype(fields)::ValueType;
                        const auto& DB = fields.options.m_db;
                        request.columns.push_back(
                            SqlColumnDesc{
                                .name = std::string{fields.name.string_view()},
                                .kind = static_cast<std::uint8_t>(ValueKindRules::of<VT>()),
                                .primary_key = DB.m_primary_key,
                                .nullable = DB.m_nullable,
                                .unique = DB.m_unique,
                                .skip_update = DB.m_skip_update,
                                .ref_table = DB.m_ref_table != nullptr ? DB.m_ref_table : "",
                                .ref_column = DB.m_ref_column != nullptr ? DB.m_ref_column : "",
                            }
                        );
                    }(),
                    ...);
            },
            Serializable<T>::fields()
        );

        return request;
    }

    /** @brief Generates `CREATE TABLE IF NOT EXISTS` for `T`. */
    template<IConnectable T>
    [[nodiscard]] static std::string build_create_sql()
    {
        std::string columns;
        std::size_t index = 0;

        std::apply(
            [&](auto... fields)
            {
                (
                    [&]
                    {
                        using VT = typename decltype(fields)::ValueType;
                        const auto& DB = fields.options.m_db;

                        if (index++ > 0) {
                            columns += ", ";
                        }

                        columns += fields.name.string_view();
                        columns += ' ';
                        columns +=
                            postgres_type(static_cast<std::uint8_t>(ValueKindRules::of<VT>()));

                        if (DB.m_primary_key) {
                            columns += " PRIMARY KEY";
                        } else if (!DB.m_nullable) {
                            columns += " NOT NULL";
                        }

                        if (DB.m_unique && !DB.m_primary_key) {
                            columns += " UNIQUE";
                        }

                        if (DB.m_ref_table != nullptr) {
                            columns +=
                                std::format(" REFERENCES {}({})", DB.m_ref_table, DB.m_ref_column);
                        }
                    }(),
                    ...);
            },
            Serializable<T>::fields()
        );

        return std::format(
            "CREATE TABLE IF NOT EXISTS {} ({})",
            Serializable<T>::table_name(),
            columns
        );
    }

    /** @brief Generates a single-row select by primary key. */
    template<IConnectable T>
    [[nodiscard]] static std::string build_select_sql(std::string_view key)
    {
        return std::format(
            "SELECT row_to_json(row) FROM (SELECT * FROM {} WHERE {} = '{}') row",
            Serializable<T>::table_name(),
            ModelInfo::pk_column_name<T>(),
            key
        );
    }

    /** @brief Generates a select by many primary keys. */
    template<IConnectable T>
    [[nodiscard]] static std::string build_select_many_sql(std::span<const std::string> keys)
    {
        std::string list;
        for (std::size_t i = 0; i < keys.size(); ++i) {
            if (i > 0) {
                list += ',';
            }
            list += std::format("'{}'", keys[i]);
        }

        return std::format(
            "SELECT json_agg(row_to_json(row)) FROM (SELECT * FROM {} WHERE {} IN ({})) row",
            Serializable<T>::table_name(),
            ModelInfo::pk_column_name<T>(),
            list
        );
    }

    /** @brief Generates a select-all query. */
    template<IConnectable T>
    [[nodiscard]] static std::string build_select_all_sql()
    {
        return std::format(
            "SELECT json_agg(row_to_json(row)) FROM {} row",
            Serializable<T>::table_name()
        );
    }

    /** @brief Generates an insert using `json_populate_record`. */
    template<IConnectable T>
    [[nodiscard]] static std::string build_insert_sql(const T& value)
    {
        return std::format(
            "INSERT INTO {} SELECT * FROM json_populate_record(NULL::{}, '{}')",
            Serializable<T>::table_name(),
            Serializable<T>::table_name(),
            Ser::encode_json(value)
        );
    }

    /** @brief Generates a bulk insert using `json_populate_recordset`. */
    template<IConnectable T>
    [[nodiscard]] static std::string build_insert_many_sql(std::span<const T> values)
    {
        std::string rows;
        for (std::size_t i = 0; i < values.size(); ++i) {
            if (i > 0) {
                rows += ',';
            }
            rows += Ser::encode_json(values[i]);
        }

        return std::format(
            "INSERT INTO {} SELECT * FROM json_populate_recordset(NULL::{}, '[{}]')",
            Serializable<T>::table_name(),
            Serializable<T>::table_name(),
            rows
        );
    }

    /** @brief Generates an update matched by primary key. */
    template<IConnectable T>
    [[nodiscard]] static std::string build_update_sql(const T& value)
    {
        std::string set_list;
        std::size_t index = 0;

        std::apply(
            [&](auto... fields)
            {
                (
                    [&]
                    {
                        const auto& DB = fields.options.m_db;
                        if (DB.m_primary_key || DB.m_skip_update) {
                            return;
                        }

                        if (index++ > 0) {
                            set_list += ", ";
                        }

                        const auto COLUMN = fields.name.string_view();
                        set_list += std::format("{} = src.{}", COLUMN, COLUMN);
                    }(),
                    ...);
            },
            Serializable<T>::fields()
        );

        return std::format(
            "UPDATE {} AS target SET {} FROM json_populate_record(NULL::{}, '{}') AS src "
            "WHERE target.{} = src.{}",
            Serializable<T>::table_name(),
            set_list,
            Serializable<T>::table_name(),
            Ser::encode_json(value),
            ModelInfo::pk_column_name<T>(),
            ModelInfo::pk_column_name<T>()
        );
    }

    /** @brief Generates an upsert matched by primary key. */
    template<IConnectable T>
    [[nodiscard]] static std::string build_upsert_sql(const T& value)
    {
        std::string update_list;
        std::size_t index = 0;

        std::apply(
            [&](auto... fields)
            {
                (
                    [&]
                    {
                        const auto& DB = fields.options.m_db;
                        if (DB.m_primary_key) {
                            return;
                        }

                        if (index++ > 0) {
                            update_list += ", ";
                        }

                        const auto COLUMN = fields.name.string_view();
                        update_list += std::format("{} = EXCLUDED.{}", COLUMN, COLUMN);
                    }(),
                    ...);
            },
            Serializable<T>::fields()
        );

        return std::format(
            "INSERT INTO {} SELECT * FROM json_populate_record(NULL::{}, '{}') "
            "ON CONFLICT ({}) DO UPDATE SET {}",
            Serializable<T>::table_name(),
            Serializable<T>::table_name(),
            Ser::encode_json(value),
            ModelInfo::pk_column_name<T>(),
            update_list
        );
    }

    /** @brief Generates a delete matched by primary key. */
    template<IConnectable T>
    [[nodiscard]] static std::string build_delete_sql(std::string_view key)
    {
        return std::format(
            "DELETE FROM {} WHERE {} = '{}'",
            Serializable<T>::table_name(),
            ModelInfo::pk_column_name<T>(),
            key
        );
    }

    /** @brief Generates a delete matching many primary keys. */
    template<IConnectable T>
    [[nodiscard]] static std::string build_delete_many_sql(std::span<const std::string> keys)
    {
        std::string list;
        for (std::size_t i = 0; i < keys.size(); ++i) {
            if (i > 0) {
                list += ',';
            }
            list += std::format("'{}'", keys[i]);
        }

        return std::format(
            "DELETE FROM {} WHERE {} IN ({})",
            Serializable<T>::table_name(),
            ModelInfo::pk_column_name<T>(),
            list
        );
    }

    /** @brief Generates a generic select from `QueryOptions`. */
    template<IConnectable T>
    [[nodiscard]] static std::string build_query_sql(const QueryOptions& options)
    {
        return std::format(
            "SELECT json_agg(row_to_json(row)) FROM ({}) row",
            build_inner_query<T>(options)
        );
    }

    /** @brief Generates the first row of a generic select. */
    template<IConnectable T>
    [[nodiscard]] static std::string build_query_first_sql(const QueryOptions& options)
    {
        QueryOptions first = options;
        first.clear_limit();

        return std::format(
            "SELECT row_to_json(row) FROM ({} LIMIT 1) row",
            build_inner_query<T>(first)
        );
    }

private:
    /** @brief Builds `SELECT ... FROM ... [JOIN] [WHERE] [ORDER BY] [LIMIT]`. */
    template<IConnectable T>
    [[nodiscard]] static std::string build_inner_query(const QueryOptions& options)
    {
        const auto TABLE = Serializable<T>::table_name();
        std::string inner = std::format("SELECT {}.* FROM {}", TABLE, TABLE);

        for (const auto& join: options.get_joins()) {
            inner += " " + join;
        }

        bool first_where = true;
        for (const auto& condition: options.get_where_conditions()) {
            inner += first_where ? " WHERE " : " AND ";
            inner += condition;
            first_where = false;
        }

        bool first_order = true;
        for (const auto& [column, ascending]: options.get_order_by_clauses()) {
            inner += first_order ? " ORDER BY " : ", ";
            inner += column;
            inner += ascending ? " ASC" : " DESC";
            first_order = false;
        }

        if (options.get_limit()) {
            inner += std::format(" LIMIT {}", *options.get_limit());
        }

        return inner;
    }
};

} // namespace serde

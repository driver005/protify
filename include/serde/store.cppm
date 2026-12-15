export module serde:store;

import std;
import serde_core;
import serde_model;
import interfaces;
import :facade;
import serde_types;
import :serializer;
import :store_sql_renderer;

export namespace serde {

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

/** @brief Model-facing SQL/cache facade backed by `Serde` and `SqlRenderer`. */
class Store
{
public:
    /** @brief Binds SQL/cache helpers to the serde service and dialect mapping. */
    explicit Store(
        const Serde& service,
        std::span<const interfaces::TypeMappingRule> mapping = {}
    ) noexcept :
        m_serde(service),
        m_sql(mapping)
    {
    }

    /** @brief Builds the generic request shape for a model and operation. */
    template<IConnectable T>
    [[nodiscard]] SqlRequest describe(std::string op) const
    {
        SqlRequest request{};
        request.op = std::move(op);
        request.table_name = std::string{Serializable<T>::table_name()};
        request.pk_column = std::string{ModelSchema<T>::pk_column_name()};

        std::apply(
            [&](const auto&... field)
            {
                (
                    [&]
                    {
                        using Field = std::remove_cvref_t<decltype(field)>;
                        using VT = typename Field::ValueType;
                        const auto& DB = field.options.m_db;
                        request.columns.push_back(
                            SqlColumnDesc{
                                .name = std::string{field.name.string_view()},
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
    [[nodiscard]] std::string build_create_sql() const
    {
        return m_sql.create(describe<T>("create"));
    }

    /** @brief Generates a single-row select by primary key. */
    template<IConnectable T>
    [[nodiscard]] std::string build_select_sql(std::string_view key) const
    {
        auto request = describe<T>("select");
        request.key = std::string{key};
        return m_sql.select(request);
    }

    /** @brief Generates a select by many primary keys. */
    template<IConnectable T>
    [[nodiscard]] std::string build_select_many_sql(std::span<const std::string> keys) const
    {
        auto request = describe<T>("select_many");
        request.keys.assign(keys.begin(), keys.end());
        return m_sql.select_many(request);
    }

    /** @brief Generates a select-all query. */
    template<IConnectable T>
    [[nodiscard]] std::string build_select_all_sql() const
    {
        return m_sql.select_all(describe<T>("select_all"));
    }

    /** @brief Generates an insert using `json_populate_record`. */
    template<IConnectable T>
    [[nodiscard]] std::string build_insert_sql(const T& value) const
    {
        auto request = describe<T>("insert");
        request.json_payload = encode_json(value);
        return m_sql.insert(request);
    }

    /** @brief Generates a bulk insert using `json_populate_recordset`. */
    template<IConnectable T>
    [[nodiscard]] std::string build_insert_many_sql(std::span<const T> values) const
    {
        std::string rows;
        for (std::size_t i = 0; i < values.size(); ++i) {
            if (i > 0) {
                rows += ',';
            }
            rows += encode_json(values[i]);
        }

        auto request = describe<T>("insert_many");
        request.json_array_payload = std::format("[{}]", rows);
        return m_sql.insert_many(request);
    }

    /** @brief Generates an update matched by primary key. */
    template<IConnectable T>
    [[nodiscard]] std::string build_update_sql(const T& value) const
    {
        auto request = describe<T>("update");
        request.json_payload = encode_json(value);
        return m_sql.update(request);
    }

    /** @brief Generates an upsert matched by primary key. */
    template<IConnectable T>
    [[nodiscard]] std::string build_upsert_sql(const T& value) const
    {
        auto request = describe<T>("upsert");
        request.json_payload = encode_json(value);
        return m_sql.upsert(request);
    }

    /** @brief Generates a delete matched by primary key. */
    template<IConnectable T>
    [[nodiscard]] std::string build_delete_sql(std::string_view key) const
    {
        auto request = describe<T>("delete");
        request.key = std::string{key};
        return m_sql.remove(request);
    }

    /** @brief Generates a delete matching many primary keys. */
    template<IConnectable T>
    [[nodiscard]] std::string build_delete_many_sql(std::span<const std::string> keys) const
    {
        auto request = describe<T>("delete_many");
        request.keys.assign(keys.begin(), keys.end());
        return m_sql.remove_many(request);
    }

    /** @brief Generates a generic select from `QueryOptions`. */
    template<IConnectable T>
    [[nodiscard]] std::string build_query_sql(const QueryOptions& options) const
    {
        return m_sql.query(query_request<T>(options));
    }

    /** @brief Generates the first row of a generic select. */
    template<IConnectable T>
    [[nodiscard]] std::string build_query_first_sql(const QueryOptions& options) const
    {
        QueryOptions first = options;
        first.clear_limit();
        return m_sql.query_first(query_request<T>(first));
    }

    /** @brief JSON-encodes a value through the loaded JSON serde plugin. */
    template<typename T>
    [[nodiscard]] std::string encode_json(const T& value) const
    {
        return m_serde.to_text(m_serde.serialize("application/json", value));
    }

    /** @brief Extracts and stringifies the primary-key field. */
    template<IConnectable T>
    [[nodiscard]] std::string pk_string(const T& value) const
    {
        std::string result;

        std::apply(
            [&](const auto&... field)
            {
                (
                    [&]
                    {
                        using Field = std::remove_cvref_t<decltype(field)>;
                        if constexpr (Field::options.m_db.m_primary_key) {
                            result =
                                field_value_to_string(serde::FieldAccess<Field>{}.value(value));
                        }
                    }(),
                    ...);
            },
            Serializable<T>::fields()
        );

        return result;
    }

    /** @brief Builds `table:pk` from an instance. */
    template<IConnectable T>
    [[nodiscard]] std::string cache_key(const T& value) const
    {
        return std::format("{}:{}", Serializable<T>::table_name(), pk_string(value));
    }

    /** @brief Builds `table:pk` from a raw primary key. */
    template<IConnectable T>
    [[nodiscard]] std::string cache_key(std::string_view pk_value) const
    {
        return std::format("{}:{}", Serializable<T>::table_name(), pk_value);
    }

    /** @brief JSON payload stored under a cache key. */
    template<IConnectable T>
    [[nodiscard]] std::string cache_value(const T& value) const
    {
        return encode_json(value);
    }

private:
    /** @brief Converts `QueryOptions` into a generic SQL request. */
    template<IConnectable T>
    [[nodiscard]] SqlRequest query_request(const QueryOptions& options) const
    {
        auto request = describe<T>("query");
        request.options.joins = options.get_joins();
        request.options.where_conditions = options.get_where_conditions();
        request.options.order_by_clauses = options.get_order_by_clauses();
        request.options.limit = options.get_limit();
        return request;
    }

    /** @brief Stringifies one field through its converter representation. */
    template<typename VT>
    [[nodiscard]] std::string field_value_to_string(const VT& value) const
    {
        using RflType = FieldConverter<VT>::rfl_type;
        RflType rfl_value = FieldConverter<VT>::to_rfl(value);

        if constexpr (std::same_as<RflType, std::string>) {
            return rfl_value;
        } else {
            return std::format("{}", rfl_value);
        }
    }

    const Serde& m_serde;
    SqlRenderer m_sql;
};

} // namespace serde

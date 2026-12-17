module;

export module serde:query;

import std;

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

} // namespace serde

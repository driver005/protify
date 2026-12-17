module;

export module serde_types:sql_query_options;

import std;

export namespace serde {

/** @brief Generic query options crossing the plugin boundary. */
struct SqlQueryOptions
{
    std::vector<std::string> joins{};
    std::vector<std::string> where_conditions{};
    std::vector<std::pair<std::string, bool>> order_by_clauses{};
    std::optional<std::size_t> limit{};
};

} // namespace serde

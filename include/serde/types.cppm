export module serde:types;

import std;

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

} // namespace serde

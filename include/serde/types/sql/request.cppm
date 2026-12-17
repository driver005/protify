module;

export module serde_types:sql_request;

import std;
import :sql_column_desc;
import :sql_query_options;

export namespace serde {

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
    std::vector<std::string> update_columns{};
    SqlQueryOptions options{};
};

} // namespace serde

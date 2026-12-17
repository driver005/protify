module;

export module serde_types:sql_column_desc;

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

} // namespace serde

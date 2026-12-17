module;

export module serde_types:value_kind;

import std;

export namespace serde {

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

} // namespace serde

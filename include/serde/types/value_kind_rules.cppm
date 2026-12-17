module;

#include <uuid.h>

export module serde_types:value_kind_rules;

import std;
import :value_kind;

export namespace serde {

/** @brief Classifies a reflected field C++ type into a generic value kind. */
struct ValueKindRules
{
    template<typename VT>
    static constexpr ValueKind of();

private:
    template<typename VT>
    static constexpr ValueKind of_inner();
};

template<typename VT>
constexpr ValueKind ValueKindRules::of()
{
    if constexpr (requires { typename VT::value_type; }) {
        using V = typename VT::value_type;
        if constexpr (std::same_as<VT, std::optional<V>>) {
            return of<V>();
        } else {
            return of_inner<VT>();
        }
    } else {
        return of_inner<VT>();
    }
}

template<typename VT>
constexpr ValueKind ValueKindRules::of_inner()
{
    if constexpr (std::same_as<VT, std::string> || std::is_enum_v<VT>) {
        return ValueKind::STRING;
    } else if constexpr (std::same_as<VT, bool>) {
        return ValueKind::BOOLEAN;
    } else if constexpr (std::same_as<VT, std::chrono::system_clock::time_point>) {
        return ValueKind::TIMESTAMP;
    } else if constexpr (std::same_as<VT, std::int64_t>) {
        return ValueKind::INT64;
    } else if constexpr (std::same_as<VT, std::uint64_t>) {
        return ValueKind::UINT64;
    } else if constexpr (std::same_as<VT, std::int32_t>) {
        return ValueKind::INT32;
    } else if constexpr (std::same_as<VT, std::uint32_t>) {
        return ValueKind::UINT32;
    } else if constexpr (std::same_as<VT, double>) {
        return ValueKind::DOUBLE;
    } else if constexpr (std::same_as<VT, float>) {
        return ValueKind::FLOAT;
    } else if constexpr (std::same_as<VT, uuids::uuid>) {
        return ValueKind::UUID;
    } else {
        return ValueKind::OTHER;
    }
}

} // namespace serde

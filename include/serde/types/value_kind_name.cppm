module;

export module serde_types:value_kind_name;

import std;
import interfaces;
import :value_kind;

export namespace serde {

/** @brief A value kind paired with the plugin mapping needed to name it. */
using ValueKindName = std::tuple<ValueKind, std::span<const interfaces::TypeMappingRule>>;

} // namespace serde

export template<>
struct std::formatter<serde::ValueKindName, char> : std::formatter<std::string_view, char>
{
    template<typename Context>
    auto format(const serde::ValueKindName& value, Context& ctx) const
    {
        const auto& [kind, mapping] = value;
        for (const auto& rule: mapping) {
            if (rule.kind == static_cast<std::uint8_t>(kind)) {
                return std::formatter<std::string_view, char>::format(rule.type_name, ctx);
            }
        }
        return std::formatter<std::string_view, char>::format(std::string_view{}, ctx);
    }
};

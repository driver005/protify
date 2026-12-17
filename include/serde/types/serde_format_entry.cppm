module;

export module serde_types:serde_format_entry;

import std;
import interfaces;

export namespace serde {

/** @brief One loaded serde format and its plugin-provided metadata. */
struct SerdeFormatEntry
{
    interfaces::ISerdeFormat* plugin{nullptr};
    std::span<const interfaces::TypeMappingRule> mapping{};
    void* data{nullptr};
};

} // namespace serde

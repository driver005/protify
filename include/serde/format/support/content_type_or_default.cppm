module;

export module serde:support_content_type_or_default;

import std;

export namespace serde::support {

/** @brief Returns `type` when set, otherwise the serializer's default content type. */
[[nodiscard]] inline std::string_view
content_type_or_default(std::string_view type, std::string_view fallback) noexcept
{
    return type.empty() ? fallback : type;
}

} // namespace serde::support

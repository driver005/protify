module;

export module serde:support_functions;

import std;
import serde_types;
import :error;

export namespace serde::support {

/** @brief Selects declared field names; an empty filter selects all fields. */
class FieldFilter
{
public:
    explicit FieldFilter(std::span<const std::string_view> fields) noexcept :
        m_fields(fields)
    {
    }

    /** @brief Returns true when `name` passes the declared field filter. */
    [[nodiscard]] bool operator()(std::string_view name) const noexcept
    {
        return m_fields.empty() || std::ranges::find(m_fields, name) != m_fields.end();
    }

private:
    std::span<const std::string_view> m_fields{};
};

/** @brief Builds a validation error with the stable wire kind. */
[[nodiscard]] inline error::AppError validation_error(std::string message)
{
    return error::AppErrorBuilder{}(serde::AppErrorKind::VALIDATION_FAILED, std::move(message));
}

/** @brief Builds the empty-request error. */
[[nodiscard]] inline error::AppError empty_request_error()
{
    return error::AppErrorBuilder{}(serde::AppErrorKind::EMPTY_REQUEST, "empty request");
}

/** @brief Builds an invalid-body error from a decode failure. */
[[nodiscard]] inline error::AppError invalid_json_error(std::string message)
{
    return error::AppErrorBuilder{}(serde::AppErrorKind::INVALID_JSON, std::move(message));
}

/** @brief Returns `type` when set, otherwise the serializer's default content type. */
[[nodiscard]] inline std::string_view
content_type_or_default(std::string_view type, std::string_view fallback) noexcept
{
    return type.empty() ? fallback : type;
}

/** @brief Copies text into transport bytes. */
[[nodiscard]] inline std::vector<std::byte> as_bytes(std::string_view text)
{
    std::vector<std::byte> bytes(text.size());
    std::ranges::transform(
        text,
        bytes.begin(),
        [](char character) noexcept
        {
            return static_cast<std::byte>(character);
        }
    );
    return bytes;
}

/** @brief Copies transport bytes into text. */
[[nodiscard]] inline std::string as_text(std::span<const std::byte> bytes)
{
    std::string text(bytes.size(), '\0');
    std::ranges::transform(
        bytes,
        text.begin(),
        [](std::byte byte) noexcept
        {
            return static_cast<char>(byte);
        }
    );
    return text;
}

} // namespace serde::support

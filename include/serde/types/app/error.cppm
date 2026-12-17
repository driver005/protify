module;

export module serde_types:app_error;

import std;
import interfaces;
import :app_error_kind;

export namespace error {

/** @brief Typed operation error data; serializes to `{"error":KIND,"message":TEXT}`. */
class AppError
{
public:
    void set_kind(serde::AppErrorKind value)
    {
        kind = std::move(value);
    }

    void set_kind_name(std::string value)
    {
        kind_name = std::move(value);
    }

    [[nodiscard]] const std::string& get_kind_name() const noexcept
    {
        return kind_name;
    }

    void set_message(std::string value)
    {
        message = std::move(value);
    }

    [[nodiscard]] const std::string& get_message() const noexcept
    {
        return message;
    }

    [[nodiscard]] interfaces::io::types::Status get_status() const noexcept
    {
        return serde::to_status(kind);
    }

    serde::AppErrorKind kind{serde::AppErrorKind::INTERNAL};
    std::string kind_name{};
    std::string message{};
};

} // namespace error

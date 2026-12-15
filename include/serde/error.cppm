module;
export module serde:error;

import std;
import interfaces;
import serde_types;
import serde_core;
import :serde_facade;

export namespace error {

/** @brief Typed operation error; serializes to `{"error":KIND,"message":TEXT}`. */
class AppError
{
public:
    void set_kind(serde::AppErrorKind value)
    {
        kind = std::move(value);
    }

    [[nodiscard]] const serde::AppErrorKind& get_kind() const noexcept
    {
        return kind;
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

    void send(
        const serde::Serde& service,
        interfaces::io::IResponse& res,
        std::function<void()> send
    ) const
    {
        res.set_status(get_status());
        res.set_body(service.serialize(serde::json_content_type, *this));
        send();
    }

    void send(const serde::Serde& service, interfaces::io::ResponseSink& sink) const
    {
        sink.set_status(get_status());
        sink.set_body(service.serialize(serde::json_content_type, *this));
        sink.send();
    }

    serde::AppErrorKind kind{serde::AppErrorKind::INTERNAL};
    std::string kind_name{};
    std::string message{};
};

/** @brief Builds `AppError` instances as a stateless functor. */
class AppErrorBuilder
{
public:
    [[nodiscard]] AppError operator()(serde::AppErrorKind kind, std::string message) const
    {
        AppError error;
        error.set_kind(kind);
        error.set_kind_name(std::format("{}", kind));
        error.set_message(std::move(message));
        return error;
    }
};

} // namespace error

template<>
class serde::Serializable<error::AppError>
{
public:
    static constexpr auto fields()
    {
        return std::tuple{
            serde::FieldDesc<
                "error",
                &error::AppError::get_kind_name,
                &error::AppError::set_kind_name,
                serde::FieldOptions{}>{},
            serde::FieldDesc<
                "message",
                &error::AppError::get_message,
                &error::AppError::set_message,
                serde::FieldOptions{}>{}
        };
    }

    static constexpr std::string_view table_name()
    {
        return "app_error";
    }
};

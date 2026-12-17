module;

export module serde_types:app_error_kind;

import std;
import interfaces;

export namespace serde {

enum class AppErrorKind : std::uint8_t
{
    EMPTY_REQUEST,
    INVALID_JSON,
    NOT_FOUND,
    UNAUTHORIZED,
    FORBIDDEN,
    INTERNAL,

    ALREADY_EXISTS,
    PRECONDITION_FAILED,
    INVALID_REQUEST,
    INTERNAL_ERROR,
    DUPLICATE_REQUEST,
    CONNECTOR_ERROR,
    VALIDATION_FAILED,
    RATE_LIMITED,
    TIMEOUT,
};

/** @brief HTTP status for an error kind. */
[[nodiscard]] inline interfaces::io::types::Status to_status(AppErrorKind kind) noexcept
{
    using interfaces::io::types::Status;

    switch (kind) {
        case AppErrorKind::EMPTY_REQUEST:
            return Status::BAD_REQUEST;
        case AppErrorKind::INVALID_JSON:
            return Status::BAD_REQUEST;
        case AppErrorKind::NOT_FOUND:
            return Status::NOT_FOUND;
        case AppErrorKind::UNAUTHORIZED:
            return Status::UNAUTHORIZED;
        case AppErrorKind::FORBIDDEN:
            return Status::FORBIDDEN;
        case AppErrorKind::INTERNAL:
            return Status::INTERNAL_SERVER_ERROR;
        case AppErrorKind::ALREADY_EXISTS:
            return Status::CONFLICT;
        case AppErrorKind::PRECONDITION_FAILED:
            return Status::CONFLICT;
        case AppErrorKind::INVALID_REQUEST:
            return Status::BAD_REQUEST;
        case AppErrorKind::INTERNAL_ERROR:
            return Status::INTERNAL_SERVER_ERROR;
        case AppErrorKind::DUPLICATE_REQUEST:
            return Status::CONFLICT;
        case AppErrorKind::CONNECTOR_ERROR:
            return Status::BAD_GATEWAY;
        case AppErrorKind::VALIDATION_FAILED:
            return Status::UNPROCESSABLE_CONTENT;
        case AppErrorKind::RATE_LIMITED:
            return Status::TOO_MANY_REQUESTS;
        case AppErrorKind::TIMEOUT:
            return Status::GATEWAY_TIMEOUT;
    }
    return Status::INTERNAL_SERVER_ERROR;
}

} // namespace serde

export template<>
struct std::formatter<serde::AppErrorKind, char> : std::formatter<std::string_view, char>
{
    template<typename Context>
    auto format(serde::AppErrorKind kind, Context& ctx) const
    {
        std::string_view name = "INTERNAL";
        switch (kind) {
            case serde::AppErrorKind::EMPTY_REQUEST:
                name = "EMPTY_REQUEST";
                break;
            case serde::AppErrorKind::INVALID_JSON:
                name = "INVALID_JSON";
                break;
            case serde::AppErrorKind::NOT_FOUND:
                name = "NOT_FOUND";
                break;
            case serde::AppErrorKind::UNAUTHORIZED:
                name = "UNAUTHORIZED";
                break;
            case serde::AppErrorKind::FORBIDDEN:
                name = "FORBIDDEN";
                break;
            case serde::AppErrorKind::INTERNAL:
                name = "INTERNAL";
                break;
            case serde::AppErrorKind::ALREADY_EXISTS:
                name = "ALREADY_EXISTS";
                break;
            case serde::AppErrorKind::PRECONDITION_FAILED:
                name = "PRECONDITION_FAILED";
                break;
            case serde::AppErrorKind::INVALID_REQUEST:
                name = "INVALID_REQUEST";
                break;
            case serde::AppErrorKind::INTERNAL_ERROR:
                name = "INTERNAL_ERROR";
                break;
            case serde::AppErrorKind::DUPLICATE_REQUEST:
                name = "DUPLICATE_REQUEST";
                break;
            case serde::AppErrorKind::CONNECTOR_ERROR:
                name = "CONNECTOR_ERROR";
                break;
            case serde::AppErrorKind::VALIDATION_FAILED:
                name = "VALIDATION_FAILED";
                break;
            case serde::AppErrorKind::RATE_LIMITED:
                name = "RATE_LIMITED";
                break;
            case serde::AppErrorKind::TIMEOUT:
                name = "TIMEOUT";
                break;
        }
        return std::formatter<std::string_view, char>::format(name, ctx);
    }
};

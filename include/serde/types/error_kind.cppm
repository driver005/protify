module;
export module serde:error_kind;

import std;
import interfaces;

export namespace error {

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

/** @brief Stable wire name for an error kind. */
[[nodiscard]] inline std::string_view to_string(AppErrorKind kind) noexcept
{
    switch (kind) {
        case AppErrorKind::EMPTY_REQUEST:
            return "EMPTY_REQUEST";
        case AppErrorKind::INVALID_JSON:
            return "INVALID_JSON";
        case AppErrorKind::NOT_FOUND:
            return "NOT_FOUND";
        case AppErrorKind::UNAUTHORIZED:
            return "UNAUTHORIZED";
        case AppErrorKind::FORBIDDEN:
            return "FORBIDDEN";
        case AppErrorKind::INTERNAL:
            return "INTERNAL";
        case AppErrorKind::ALREADY_EXISTS:
            return "ALREADY_EXISTS";
        case AppErrorKind::PRECONDITION_FAILED:
            return "PRECONDITION_FAILED";
        case AppErrorKind::INVALID_REQUEST:
            return "INVALID_REQUEST";
        case AppErrorKind::INTERNAL_ERROR:
            return "INTERNAL_ERROR";
        case AppErrorKind::DUPLICATE_REQUEST:
            return "DUPLICATE_REQUEST";
        case AppErrorKind::CONNECTOR_ERROR:
            return "CONNECTOR_ERROR";
        case AppErrorKind::VALIDATION_FAILED:
            return "VALIDATION_FAILED";
        case AppErrorKind::RATE_LIMITED:
            return "RATE_LIMITED";
        case AppErrorKind::TIMEOUT:
            return "TIMEOUT";
    }
    return "INTERNAL";
}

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

} // namespace error

template<>
struct std::formatter<error::AppErrorKind, char> : std::formatter<std::string_view, char>
{
    template<typename Context>
    auto format(error::AppErrorKind kind, Context& ctx) const
    {
        return std::formatter<std::string_view, char>::format(error::to_string(kind), ctx);
    }
};

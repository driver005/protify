module;

export module serde:support_empty_request_error;

import std;
import serde_types;
import :error;

export namespace serde::support {

/** @brief Builds the empty-request error. */
[[nodiscard]] inline error::AppError empty_request_error()
{
    return error::AppErrorBuilder{}(serde::AppErrorKind::EMPTY_REQUEST, "empty request");
}

} // namespace serde::support

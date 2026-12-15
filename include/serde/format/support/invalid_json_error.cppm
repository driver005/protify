module;

export module serde:support_invalid_json_error;

import std;
import serde_types;
import :error;

export namespace serde::support {

/** @brief Builds an invalid-body error from a decode failure. */
[[nodiscard]] inline error::AppError invalid_json_error(std::string message)
{
    return error::AppErrorBuilder{}(serde::AppErrorKind::INVALID_JSON, std::move(message));
}

} // namespace serde::support

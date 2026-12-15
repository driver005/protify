module;

export module serde:support_validation_error;

import std;
import serde_types;
import :error;

export namespace serde::support {

/** @brief Builds a validation error with the stable wire kind. */
[[nodiscard]] inline error::AppError validation_error(std::string message)
{
    return error::AppErrorBuilder{}(serde::AppErrorKind::VALIDATION_FAILED, std::move(message));
}

} // namespace serde::support

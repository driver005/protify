module;

export module serde:support_check_field;

import std;
import serde_core;
import :error;
import :support_validate_field;

export namespace serde::support {

/** @brief Records the first field validation failure, if any. */
template<class Fd, class T>
void check_field(std::optional<error::AppError>& failure, const T& object)
{
    if (!failure) {
        failure = validate_field<Fd>(serde::FieldAccess::value<Fd>(object));
    }
}

} // namespace serde::support

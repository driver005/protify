module;

export module serde:support_validate_field;

import std;
import :error;
import :support_is_empty;
import :support_is_present;
import :support_matches_pattern;
import :support_validation_error;
import :support_wire_key;

export namespace serde::support {

/** @brief Runs one field's configured validation rules in declaration order. */
template<class Fd, class V>
[[nodiscard]] std::optional<error::AppError> validate_field(const V& value)
{
    const std::string name{wire_key<Fd>()};
    if (Fd::options.m_required && !is_present(value)) {
        return validation_error(std::format("required field '{}' is missing", name));
    }
    if (Fd::options.m_non_empty && is_empty(value)) {
        return validation_error(std::format("field '{}' must not be empty", name));
    }
    if (!Fd::options.m_pattern.empty() && !matches_pattern(Fd::options.m_pattern.view(), value)) {
        return validation_error(std::format("field '{}' failed pattern validation", name));
    }
    if (Fd::options.m_validator != nullptr &&
        !Fd::options.m_validator(static_cast<const void*>(std::addressof(value)))) {
        return validation_error(std::format("field '{}' failed validation", name));
    }
    return std::nullopt;
}

} // namespace serde::support

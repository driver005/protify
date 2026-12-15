module;

export module serde:support_validate_model;

import std;
import :error;
import :support_has_validate;
import :support_validate_fields;
import :support_validation_error;

export namespace serde::support {

/** @brief Runs model-level and field-level validation for `object`. */
template<class T>
[[nodiscard]] std::expected<void, error::AppError> validate_model(const T& object)
{
    if constexpr (IHasValidate<T>) {
        if (!object.validate()) {
            return std::unexpected{validation_error("validation failed")};
        }
    }
    return validate_fields(object);
}

} // namespace serde::support

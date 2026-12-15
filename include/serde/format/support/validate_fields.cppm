module;

export module serde:support_validate_fields;

import std;
import serde_core;
import :error;
import :support_check_field;

export namespace serde::support {

/** @brief Validates every field of `object` in declaration order. */
template<class T>
[[nodiscard]] std::expected<void, error::AppError> validate_fields(const T& object)
{
    std::optional<error::AppError> failure{};
    std::apply(
        [&](const auto&... field)
        {
            (check_field<std::remove_cvref_t<decltype(field)>>(failure, object), ...);
        },
        serde::Serializable<T>::fields()
    );
    if (failure) {
        return std::unexpected{std::move(*failure)};
    }
    return {};
}

} // namespace serde::support

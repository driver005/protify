module;

export module serde_types:app_error_builder;

import std;
import :app_error;
import :app_error_kind;

export namespace error {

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

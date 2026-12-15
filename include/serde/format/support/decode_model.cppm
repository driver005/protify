module;

export module serde:support_decode_model;

import std;
import :error;
import :serde_facade;
import :support_empty_request_error;
import :support_invalid_json_error;

export namespace serde::support {

/** @brief Decodes a request body into `T`, mapping empty/invalid input to `AppError`. */
template<class T>
[[nodiscard]] std::expected<T, error::AppError>
decode_model(std::string_view content_type, std::string_view data)
{
    if (data.empty()) {
        return std::unexpected{empty_request_error()};
    }
    auto parsed = serde::Ser::deserialize<T>(content_type, data);
    if (!parsed) {
        return std::unexpected{invalid_json_error(parsed.error())};
    }
    return std::move(*parsed);
}

} // namespace serde::support

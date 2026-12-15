module;

#include <rfl/json.hpp>

export module mock_json_format;

import std;
import interfaces;

/** @brief Minimal JSON ISerdeFormat fixture for host-side tests. */
export class MockJsonFormat final : public interfaces::ISerdeFormat
{
public:
    [[nodiscard]] std::string_view content_type() const noexcept override
    {
        return "application/json";
    }

    [[nodiscard]] std::string_view format_name() const noexcept override
    {
        return "mock-json";
    }

    [[nodiscard]] std::expected<std::string, std::string>
    encode(const interfaces::Value& value) const override
    {
        try {
            return rfl::json::write(value);
        } catch (const std::exception& error) {
            return std::unexpected{std::string{error.what()}};
        }
    }

    [[nodiscard]] std::expected<interfaces::Value, std::string>
    decode(std::string_view data) const override
    {
        auto result = rfl::json::read<interfaces::Value>(std::string{data});
        if (!result) {
            return std::unexpected{std::string{result.error().what()}};
        }
        return std::move(*result);
    }
};

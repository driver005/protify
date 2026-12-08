module;

#include <congelado/cpp_plugin.hpp>
#include <rfl/json.hpp>

export module serde_json_plugin;

import std;
import interfaces;
import serde;

namespace {

class JsonFormat final : public interfaces::ISerdeFormat
{
public:
    [[nodiscard]] std::string_view content_type() const noexcept override
    {
        return "application/json";
    }

    [[nodiscard]] std::string_view format_name() const noexcept override
    {
        return "json";
    }

    [[nodiscard]] std::expected<std::string, std::string>
    encode(const rfl::Generic& value) const override
    {
        try {
            return rfl::json::write(value);
        } catch (const std::exception& error) {
            return std::unexpected(error.what());
        }
    }

    [[nodiscard]] std::expected<rfl::Generic, std::string>
    decode(std::string_view data) const override
    {
        auto result = rfl::json::read<rfl::Generic>(std::string{data});
        if (!result) {
            return std::unexpected(std::string{result.error().what()});
        }
        return std::move(*result);
    }
};

class JsonSerdePlugin final : public plugin::CppPlugin
{
public:
    static std::string_view plugin_name()
    {
        return "serde_json";
    }

    static std::string_view plugin_version()
    {
        return "1.0.0";
    }

    static std::uint32_t plugin_capabilities()
    {
        return CONGELADO_CAP_SERDE;
    }

    std::string_view name() const override
    {
        return plugin_name();
    }

    std::string_view version() const override
    {
        return plugin_version();
    }

    std::uint32_t capabilities() const noexcept override
    {
        return plugin_capabilities();
    }

    std::int32_t on_ready() override
    {
        auto* registry = static_cast<serde::SerdeFormatRegistry*>(service(CONGELADO_SERVICE_SERDE));
        if (registry == nullptr) {
            return -1;
        }
        registry->add_format(std::make_shared<JsonFormat>());
        return 0;
    }

private:
    [[nodiscard]] void* service(std::uint32_t id) const
    {
        const auto* host = this->host();
        if (host == nullptr) {
            return nullptr;
        }
        CongeladoValue out{};
        if (host->service_call(host->ctx, id, 0, nullptr, 0, &out) != 0 ||
            out.tag != CONGELADO_VALUE_HANDLE) {
            return nullptr;
        }
        return out.ptr;
    }
};

} // namespace

CONGELADO_CPP_PLUGIN(JsonSerdePlugin)

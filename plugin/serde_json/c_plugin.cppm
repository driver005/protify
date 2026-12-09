module;

#include <congelado/cpp_plugin.hpp>
#include <rfl/json.hpp>

export module serde_json_plugin;

import std;
import interfaces;

namespace {

class JsonSerdePlugin final : public plugin::CppPlugin, public interfaces::ISerdeFormat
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

    // ─── interfaces::ISerdeFormat ────────────────────────────────────────────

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

    // ─── plugin ABI ──────────────────────────────────────────────────────────

    /**
     * @brief Operation 0 hands the host this plugin's capability interface.
     *
     * `PluginRuntime` stores that handle in the process-wide `PluginRegister`, keyed by the
     * plugin's capability bits. The pointer is converted to `ISerdeFormat*` inside the plugin
     * image (where the multiple-inheritance offset is known), never on the host side.
     */
    std::int32_t call(
        std::uint32_t operation,
        const CongeladoValue* /*args*/,
        std::size_t /*arg_count*/,
        CongeladoValue* out
    ) override
    {
        if (operation != 0 || out == nullptr) {
            return -1;
        }
        out->tag = CONGELADO_VALUE_HANDLE;
        out->flags = 0;
        out->ptr = static_cast<interfaces::ISerdeFormat*>(this);
        return 0;
    }
};

} // namespace

CONGELADO_CPP_PLUGIN(JsonSerdePlugin)

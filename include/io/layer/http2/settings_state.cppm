module;
// TODO: Remove if std module is fixed i can not switch to libc++ for now so this is really killing
// me
#include <ranges>

export module io_layer_http2:settings_state;

import std;
import io_types;
import io_extension_ping;
import error;
import io_base_compressions;
import shared;
import telemetry;
import :consts;
import :frame;


export namespace io::layer::http2 {

enum class SettingsState : std::uint8_t
{
    UNACKNOWLEDGED = 0,
    ACKNOWLEDGED = 1,
    IMPLEMENTED = 2
};

} // namespace io::layer::http2

export template<>
class std::formatter<io::layer::http2::SettingsState>
{
public:
    /**
     * @brief Accepts any format spec and consumes none of it.
     * @param ctx the parse context.
     * @return an iterator at the start of `ctx`, unmoved — no spec characters consumed.
     */
    static constexpr auto parse(std::format_parse_context& ctx)
    {
        return ctx.begin();
    }

    /**
     * @brief Formats a `SettingsState` as its enumerator name, or `"UNKNOWN"` if it grew legs.
     * @tparam FormatContext the format context type, deduced per `std::format` call site.
     * @param state the state to format.
     * @param ctx the format context to write into.
     * @return an output iterator past the written text.
     */
    template<typename FormatContext>
    auto format(io::layer::http2::SettingsState state, FormatContext& ctx) const
    {
        std::string_view name = "UNKNOWN";
        // Map each known enumerator to its name; anything unrecognized keeps the "UNKNOWN" default.
        switch (state) {
            using enum io::layer::http2::SettingsState;
            case UNACKNOWLEDGED:
                name = "UNACKNOWLEDGED";
                break;
            case ACKNOWLEDGED:
                name = "ACKNOWLEDGED";
                break;
            case IMPLEMENTED:
                name = "IMPLEMENTED";
                break;
        }
        return std::format_to(ctx.out(), "{}", name);
    }
};

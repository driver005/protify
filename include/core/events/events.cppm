export module core_events;

import std;
import core_logger;

namespace core::events {

/// @brief Escapes a value for embedding inside a JSON string literal.
[[nodiscard]] inline std::string escape_json(std::string_view value)
{
    std::string out;
    out.reserve(value.size());
    for (char character: value) {
        switch (character) {
            case '"':
                out += "\\\"";
                break;
            case '\\':
                out += "\\\\";
                break;
            case '\n':
                out += "\\n";
                break;
            case '\r':
                out += "\\r";
                break;
            case '\t':
                out += "\\t";
                break;
            default:
                out += character;
        }
    }
    return out;
}

/// @brief Flattens a string/string payload map into a JSON object.
[[nodiscard]] inline std::string
to_json(const std::unordered_map<std::string, std::string>& payload)
{
    std::string out = "{";
    bool first = true;
    for (const auto& [key, value]: payload) {
        if (!first) {
            out += ",";
        }
        first = false;
        out += std::format(R"("{}":"{}")", escape_json(key), escape_json(value));
    }
    out += "}";
    return out;
}

} // namespace core::events

export namespace core::events {

/**
 * @brief Publishes one event as a trace-level log line.
 *
 * There is no event bus in the standalone web server: no sinks are registered, so the
 * previous implementation dropped every event. Logging keeps the 186 existing call sites
 * observable without carrying the plugin interface and registry.
 */
inline void publish(
    std::string_view event_name,
    std::unordered_map<std::string, std::string> payload = {}
) noexcept
{
    core::logger::debug("events", "{}: {}", event_name, to_json(payload));
}

} // namespace core::events

#ifdef CONGELADO_TEST
namespace core::events::tests {
using namespace boost::ut;

suite<"events::publish"> publish_suite = []
{
    "publish does not throw"_test = []
    {
        expect(nothrow(
            []
            {
                core::events::publish("test.event", {{"key", "value"}});
            }
        ));
    };

    "payload is encoded as JSON with escaped values"_test = []
    {
        const auto json = core::events::to_json({{"msg", "a \"quoted\" \\ value"}});
        expect(json == R"({"msg":"a \"quoted\" \\ value"})");
    };
};

} // namespace core::events::tests
#endif

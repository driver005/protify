export module telemetry:otel_publish;

import std;
import interfaces;
import :otel_registry;
import :otel_telemetry;

namespace telemetry {

void Telemetry::event(
    std::string_view event_name,
    std::unordered_map<std::string, std::string> payload
) const noexcept
{
    try {
        std::vector<interfaces::Attribute> attrs;
        attrs.reserve(payload.size());
        for (const auto& [key, value]: payload) {
            attrs.emplace_back(interfaces::Attribute{key, std::string_view{value}});
        }

        counter(event_name, 1.0, attrs);

        auto* registry = LogRecordRegistry::get_active();
        if (registry == nullptr || !registry->has_provider()) {
            return;
        }

        const interfaces::LogRecord record{
            .body = event_name,
            .severity = interfaces::LogSeverity::INFO,
            .attrs = std::span<const interfaces::Attribute>{attrs},
        };
        for (const auto& provider: registry->get_providers()) {
            if (provider) {
                provider->emit(record);
            }
        }
    } catch (...) {
        // Telemetry must never take the caller down with it.
    }
}

} // namespace telemetry

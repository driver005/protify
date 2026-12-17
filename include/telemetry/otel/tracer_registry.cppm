export module telemetry:otel_tracer_registry;

import std;
import interfaces;

export namespace telemetry {

/** @brief Holds every tracer provider for one process. */
class TracerRegistry
{
public:
    /** @brief Registers a provider so it starts receiving every fanned-out span. */
    void add_provider(std::shared_ptr<interfaces::ITracerProvider> provider)
    {
        if (provider) {
            m_providers.push_back(std::move(provider));
        }
    }

    /** @brief Whether the registry currently holds any provider. */
    [[nodiscard]] bool has_provider() const noexcept
    {
        return !m_providers.empty();
    }

    /** @brief Providers currently registered, in registration order. */
    [[nodiscard]] const std::vector<std::shared_ptr<interfaces::ITracerProvider>>&
    get_providers() const noexcept
    {
        return m_providers;
    }

private:
    std::vector<std::shared_ptr<interfaces::ITracerProvider>> m_providers;
};

} // namespace telemetry

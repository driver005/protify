export module telemetry:otel_log_record_registry;

import std;
import interfaces;

export namespace telemetry {

/** @brief Holds every log-record provider for one process. */
class LogRecordRegistry
{
public:
    /** @brief Registers a provider so it starts receiving every fanned-out log record. */
    void add_provider(std::shared_ptr<interfaces::ILogRecordProvider> provider)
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
    [[nodiscard]] const std::vector<std::shared_ptr<interfaces::ILogRecordProvider>>&
    get_providers() const noexcept
    {
        return m_providers;
    }

    /** @brief Drops every registered provider. */
    void clear() noexcept
    {
        m_providers.clear();
    }

private:
    std::vector<std::shared_ptr<interfaces::ILogRecordProvider>> m_providers;
};

} // namespace telemetry

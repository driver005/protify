export module telemetry:registry;

import std;
import interfaces;

export namespace telemetry {

/** @brief Shared registry for loggers and tracer/meter/log-record providers. */
class Registry
{
public:
    /** @brief Registers a logger fan-out sink. */
    void add_logger(std::shared_ptr<interfaces::ILogger> logger)
    {
        if (logger) {
            m_loggers.push_back(std::move(logger));
        }
    }

    /** @brief Registers a tracer provider. */
    void add_tracer_provider(std::shared_ptr<interfaces::ITracerProvider> provider)
    {
        if (provider) {
            m_tracer_providers.push_back(std::move(provider));
        }
    }

    /** @brief Registers a meter provider. */
    void add_meter_provider(std::shared_ptr<interfaces::IMeterProvider> provider)
    {
        if (provider) {
            m_meter_providers.push_back(std::move(provider));
        }
    }

    /** @brief Registers a log-record provider. */
    void add_log_record_provider(std::shared_ptr<interfaces::ILogRecordProvider> provider)
    {
        if (provider) {
            m_log_record_providers.push_back(std::move(provider));
        }
    }

    /** @brief Registered loggers, in registration order. */
    [[nodiscard]] const std::vector<std::shared_ptr<interfaces::ILogger>>& loggers() const noexcept
    {
        return m_loggers;
    }

    /** @brief Registered tracer providers, in registration order. */
    [[nodiscard]] const std::vector<std::shared_ptr<interfaces::ITracerProvider>>&
    tracer_providers() const noexcept
    {
        return m_tracer_providers;
    }

    /** @brief Registered meter providers, in registration order. */
    [[nodiscard]] const std::vector<std::shared_ptr<interfaces::IMeterProvider>>&
    meter_providers() const noexcept
    {
        return m_meter_providers;
    }

    /** @brief Registered log-record providers, in registration order. */
    [[nodiscard]] const std::vector<std::shared_ptr<interfaces::ILogRecordProvider>>&
    log_record_providers() const noexcept
    {
        return m_log_record_providers;
    }

    /** @brief Drops every registered sink/provider. */
    void clear() noexcept
    {
        m_loggers.clear();
        m_tracer_providers.clear();
        m_meter_providers.clear();
        m_log_record_providers.clear();
    }

    /** @brief Drops only log-record providers. */
    void clear_log_records() noexcept
    {
        m_log_record_providers.clear();
    }

private:
    std::vector<std::shared_ptr<interfaces::ILogger>> m_loggers;
    std::vector<std::shared_ptr<interfaces::ITracerProvider>> m_tracer_providers;
    std::vector<std::shared_ptr<interfaces::IMeterProvider>> m_meter_providers;
    std::vector<std::shared_ptr<interfaces::ILogRecordProvider>> m_log_record_providers;
};

} // namespace telemetry

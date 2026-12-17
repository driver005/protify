export module telemetry:registry;

import std;
import interfaces;

export namespace telemetry {

/**
 * @brief Holds every registered logger for one process.
 * @note Instance-owned, not a singleton: one lives in the app context or worker `main()`.
 */
class LoggerRegistry
{
public:
    // Appends a logger. No-op if null. Multiple loggers all receive every message.
    /**
     * @brief Registers a logger so it starts receiving every fanned-out call.
     * @note Null loggers are silently dropped, and there is no unregister.
     * @param logger the logger instance to add.
     */
    void add_logger(std::shared_ptr<interfaces::ILogger> logger)
    {
        if (logger) {
            m_loggers.push_back(std::move(logger));
        }
    }

    /**
     * @brief Checks whether the registry currently holds any logger.
     * @return true if at least one logger is registered.
     */
    [[nodiscard]] bool has_logger() const noexcept
    {
        return !m_loggers.empty();
    }

    /**
     * @brief Gets every logger currently registered, in registration order.
     * @return the full list of registered loggers.
     */
    [[nodiscard]] const std::vector<std::shared_ptr<interfaces::ILogger>>&
    get_loggers() const noexcept
    {
        return m_loggers;
    }

private:
    std::vector<std::shared_ptr<interfaces::ILogger>> m_loggers;
};

} // namespace telemetry

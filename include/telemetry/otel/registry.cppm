export module telemetry:otel_registry;

import std;
import interfaces;

export namespace telemetry {

/**
 * @brief Holds every tracer provider for one process.
 * @note Instance-owned and fan-out: every provider receives every span.
 * @note Only `s_active`, a single pointer, is process-global.
 */
class TracerRegistry
{
public:
    /**
     * @brief Registers a provider so it starts receiving every fanned-out span.
     * @note Null providers are silently dropped, and there is no unregister.
     * @param provider the provider instance to add.
     */
    void add_provider(std::shared_ptr<interfaces::ITracerProvider> provider)
    {
        if (provider) {
            m_providers.push_back(std::move(provider));
        }
    }

    /**
     * @brief Checks whether the registry currently holds any provider.
     * @return true if at least one provider is registered.
     */
    [[nodiscard]] bool has_provider() const noexcept
    {
        return !m_providers.empty();
    }

    /**
     * @brief Gets every provider currently registered, in registration order.
     * @return the full list of registered tracer providers.
     */
    [[nodiscard]] const std::vector<std::shared_ptr<interfaces::ITracerProvider>>&
    get_providers() const noexcept
    {
        return m_providers;
    }

    /**
     * @brief Points the ambient tracing facade at this instance.
     * @param registry the instance to make active, or `nullptr` to clear it.
     */
    static void set_active(TracerRegistry* registry) noexcept
    {
        s_active = registry;
    }

    /**
     * @brief Gets the currently active registry, if one was set.
     * @return the active registry, or `nullptr` if `set_active()` was never called.
     */
    [[nodiscard]] static TracerRegistry* get_active() noexcept
    {
        return s_active;
    }

private:
    std::vector<std::shared_ptr<interfaces::ITracerProvider>> m_providers;
    static inline TracerRegistry* s_active{nullptr};
};

/**
 * @brief Holds every meter provider for one process.
 * @note Same fan-out, instance-owned shape as `TracerRegistry`.
 */
class MeterRegistry
{
public:
    /**
     * @brief Registers a provider so it starts receiving every fanned-out metric point.
     * @note Null providers are silently dropped, and there is no unregister.
     * @param provider the provider instance to add.
     */
    void add_provider(std::shared_ptr<interfaces::IMeterProvider> provider)
    {
        if (provider) {
            m_providers.push_back(std::move(provider));
        }
    }

    /**
     * @brief Checks whether the registry currently holds any provider.
     * @return true if at least one provider is registered.
     */
    [[nodiscard]] bool has_provider() const noexcept
    {
        return !m_providers.empty();
    }

    /**
     * @brief Gets every provider currently registered, in registration order.
     * @return the full list of registered meter providers.
     */
    [[nodiscard]] const std::vector<std::shared_ptr<interfaces::IMeterProvider>>&
    get_providers() const noexcept
    {
        return m_providers;
    }

    /**
     * @brief Points the ambient metrics facade at this instance.
     * @param registry the instance to make active, or `nullptr` to clear it.
     */
    static void set_active(MeterRegistry* registry) noexcept
    {
        s_active = registry;
    }

    /**
     * @brief Gets the currently active registry, if one was set.
     * @return the active registry, or `nullptr` if `set_active()` was never called.
     */
    [[nodiscard]] static MeterRegistry* get_active() noexcept
    {
        return s_active;
    }

private:
    std::vector<std::shared_ptr<interfaces::IMeterProvider>> m_providers;
    static inline MeterRegistry* s_active{nullptr};
};

/**
 * @brief Holds every log-record provider for one process.
 * @note `OtelLogBridge` forwards every log record to these providers.
 * @note Same fan-out, instance-owned shape as the other registries.
 */
class LogRecordRegistry
{
public:
    /**
     * @brief Registers a provider so it starts receiving every fanned-out log record.
     * @note Null providers are silently dropped, and there is no unregister.
     * @param provider the provider instance to add.
     */
    void add_provider(std::shared_ptr<interfaces::ILogRecordProvider> provider)
    {
        if (provider) {
            m_providers.push_back(std::move(provider));
        }
    }

    /**
     * @brief Checks whether the registry currently holds any provider.
     * @return true if at least one provider is registered.
     */
    [[nodiscard]] bool has_provider() const noexcept
    {
        return !m_providers.empty();
    }

    /**
     * @brief Gets every provider currently registered, in registration order.
     * @return the full list of registered log-record providers.
     */
    [[nodiscard]] const std::vector<std::shared_ptr<interfaces::ILogRecordProvider>>&
    get_providers() const noexcept
    {
        return m_providers;
    }

    /**
     * @brief Points the ambient `OtelLogBridge` at this instance.
     * @param registry the instance to make active, or `nullptr` to clear it.
     */
    static void set_active(LogRecordRegistry* registry) noexcept
    {
        s_active = registry;
    }

    /**
     * @brief Gets the currently active registry, if one was set.
     * @return the active registry, or `nullptr` if `set_active()` was never called.
     */
    [[nodiscard]] static LogRecordRegistry* get_active() noexcept
    {
        return s_active;
    }

    /**
     * @brief Drops every registered provider.
     * @warning Call it before tearing down the plugins that own those providers.
     * @warning Otherwise shutdown logging reenters a provider mid-teardown and segfaults.
     */
    void clear() noexcept
    {
        m_providers.clear();
    }

private:
    std::vector<std::shared_ptr<interfaces::ILogRecordProvider>> m_providers;
    static inline LogRecordRegistry* s_active{nullptr};
};

} // namespace telemetry

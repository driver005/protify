export module config:config_data;

import std;
import :plugin_config;

export namespace config {

// Top-level config. Only [plugins.*] sections exist — logger is just another plugin.
class Config
{
public:
    /** @brief Default-constructs a config with no plugins registered. */
    Config() = default;

    /**
     * @brief Registers a plugin under its own name, replacing any existing entry.
     * @param plugin the plugin config to add, keyed by its `get_name()`.
     */
    void add_plugin(PluginConfig plugin)
    {
        m_plugins[plugin.get_name()] = std::move(plugin);
    }

    /**
     * @brief Read-only view over every registered plugin, keyed by name.
     * @return all plugin configs, name to `PluginConfig`.
     */
    [[nodiscard]] const std::unordered_map<std::string, PluginConfig>& get_plugins() const noexcept
    {
        return m_plugins;
    }

    /**
     * @brief Mutable view over the same plugin map, with no copy required.
     * @return all plugin configs, name to `PluginConfig`.
     */
    std::unordered_map<std::string, PluginConfig>& get_plugins() noexcept
    {
        return m_plugins;
    }

    /**
     * @brief Registers the chosen provider(s) for one capability.
     * @note A bare string becomes a one-element list; logger fans out, database takes the first.
     * @param capability the capability name, e.g. `database`, `search`, or `logger`.
     * @param providers the plugin stem names chosen for it, in preference order.
     */
    void add_provider(std::string capability, std::vector<std::string> providers)
    {
        m_providers[std::move(capability)] = std::move(providers);
    }

    /**
     * @brief Read-only view over every capability's chosen provider list.
     * @return provider selections, capability name to ordered plugin stem names.
     */
    [[nodiscard]] const std::unordered_map<std::string, std::vector<std::string>>&
    get_providers() const noexcept
    {
        return m_providers;
    }

    /**
     * @brief Sets the process-wide thread count from the top-level `threads` key.
     * @note Absent means callers fall back to `std::thread::hardware_concurrency()`.
     * @param threads the worker-thread count to run.
     */
    void set_threads(std::size_t threads) noexcept
    {
        m_threads = threads;
    }

    /**
     * @brief Gets the configured thread count, if the `threads` key was set.
     * @return the configured thread count, or `std::nullopt` if unset.
     */
    [[nodiscard]] const std::optional<std::size_t>& get_threads() const noexcept
    {
        return m_threads;
    }

private:
    std::unordered_map<std::string, PluginConfig> m_plugins;
    std::unordered_map<std::string, std::vector<std::string>> m_providers;
    std::optional<std::size_t> m_threads;
};

} // namespace config

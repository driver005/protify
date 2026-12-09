export module config:types;

import std;

export namespace config {

// Config for one plugin section. All TOML keys are stored verbatim in m_fields
// and forwarded to the plugin's configure() via the C CongeladoConfig.
// The plugin itself owns the interpretation of every key — no host-side schema.
class PluginConfig
{
public:
    /** @brief Default-constructs a plugin config with empty name, type, and fields. */
    PluginConfig() = default;

    /**
     * @brief Sets the plugin's name.
     * @param name the plugin name to store.
     */
    void set_name(std::string name)
    {
        m_name = std::move(name);
    }

    /**
     * @brief Sets the plugin's type, the `type` key pulled from its section.
     * @param type the plugin type to store.
     */
    void set_type(std::string type)
    {
        m_type = std::move(type);
    }

    /**
     * @brief Stashes one raw key/value pair verbatim, with no interpretation.
     * @note The plugin owns the meaning of every key; there is no host-side schema.
     * @param key the config key.
     * @param value the config value, already stringified by the caller.
     */
    void add_field(std::string key, std::string value)
    {
        m_fields[std::move(key)] = std::move(value);
    }

    /**
     * @brief Gets the plugin's name.
     * @return the plugin name.
     */
    [[nodiscard]] const std::string& get_name() const noexcept
    {
        return m_name;
    }

    /**
     * @brief Gets the plugin's type.
     * @return the plugin type.
     */
    [[nodiscard]] const std::string& get_type() const noexcept
    {
        return m_type;
    }

    /**
     * @brief Read-only view over every field stashed for this plugin.
     * @return all key/value fields for this plugin section.
     */
    [[nodiscard]] const std::unordered_map<std::string, std::string>& get_fields() const noexcept
    {
        return m_fields;
    }

    /**
     * @brief Mutable view over the same fields, with no copy required.
     * @return all key/value fields for this plugin section.
     */
    std::unordered_map<std::string, std::string>& get_fields() noexcept
    {
        return m_fields;
    }

private:
    std::string m_name;
    std::string m_type;
    std::unordered_map<std::string, std::string> m_fields;
};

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

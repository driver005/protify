export module config:plugin_config;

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

} // namespace config

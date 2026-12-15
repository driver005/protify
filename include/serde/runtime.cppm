export module serde_runtime;

import std;
import interfaces;

export namespace serde {

/** @brief One loaded serde format and its plugin-provided metadata. */
struct SerdeFormatEntry
{
    interfaces::ISerdeFormat* plugin{nullptr};
    std::span<const interfaces::TypeMappingRule> mapping{};
    void* data{nullptr};
};

/**
 * @brief Content-type lookup for loaded serde plugins.
 *
 * Populated by the plugin runtime while loading plugins. No locking: the map is built
 * before traffic starts and cleared during shutdown.
 */
class SerdeRuntime
{
public:
    /**
     * @brief Registers a serde format under its content type.
     * @param plugin the loaded format plugin.
     * @param mapping the plugin's type mapping table.
     * @param data optional plugin-owned context.
     * @return false when the content type is already registered.
     */
    [[nodiscard]] bool add(
        interfaces::ISerdeFormat& plugin,
        std::span<const interfaces::TypeMappingRule> mapping,
        void* data = nullptr
    )
    {
        const std::string KEY{plugin.content_type()};
        if (m_formats.contains(KEY)) {
            return false;
        }
        m_formats.emplace(
            KEY,
            SerdeFormatEntry{
                .plugin = &plugin,
                .mapping = mapping,
                .data = data,
            }
        );
        return true;
    }

    /** @brief Finds a loaded format by its content type. */
    [[nodiscard]] const SerdeFormatEntry*
    find(std::string_view content_type) const noexcept
    {
        const auto FOUND = m_formats.find(std::string{content_type});
        return FOUND != m_formats.end() ? &FOUND->second : nullptr;
    }

    /** @brief Drops every loaded format before plugins unload. */
    void clear() noexcept
    {
        m_formats.clear();
    }

private:
    std::unordered_map<std::string, SerdeFormatEntry> m_formats;
};

} // namespace serde

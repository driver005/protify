export module plugin_register;

import std;

export namespace plugin {

/**
 * @brief One loaded plugin in the process-wide register.
 *
 * `instance` is the type-erased plugin object created by the C ABI. Interface-specific
 * handles live in `interfaces`, keyed by capability bit, so one register can hold protocol,
 * serde, OTEL, and any future plugin kind without a per-interface registry.
 */
struct PluginEntry
{
    std::string name{};
    std::string version{};
    std::uint32_t capabilities{0};
    void* instance{nullptr};
    std::unordered_map<std::uint32_t, void*> interfaces{};
};

/**
 * @brief The one process-wide plugin register.
 *
 * No mutex: entries are written only during plugin startup/shutdown, before or after
 * request traffic. Reads happen while the entry set is stable. Do not load or unload plugins
 * while requests are being served.
 */
class PluginRegister
{
public:
    static PluginRegister& instance()
    {
        static PluginRegister registry;
        return registry;
    }

    PluginRegister(const PluginRegister&) = delete;
    PluginRegister& operator=(const PluginRegister&) = delete;
    PluginRegister(PluginRegister&&) = delete;
    PluginRegister& operator=(PluginRegister&&) = delete;

    void add(PluginEntry entry)
    {
        for (auto& existing: m_entries) {
            if (existing.name == entry.name) {
                existing = std::move(entry);
                return;
            }
        }
        m_entries.push_back(std::move(entry));
    }

    void remove(std::string_view name)
    {
        std::erase_if(
            m_entries,
            [name](const PluginEntry& entry)
            {
                return entry.name == name;
            }
        );
    }

    void clear() noexcept
    {
        m_entries.clear();
    }

    void set_interface(std::string_view name, std::uint32_t capability, void* handle)
    {
        for (auto& entry: m_entries) {
            if (entry.name == name) {
                entry.interfaces[capability] = handle;
                return;
            }
        }
        PluginEntry entry{};
        entry.name = std::string{name};
        entry.capabilities = capability;
        entry.interfaces[capability] = handle;
        m_entries.push_back(std::move(entry));
    }

    [[nodiscard]] std::span<const PluginEntry> entries() const noexcept
    {
        return m_entries;
    }

    [[nodiscard]] void* find(std::string_view name) const noexcept
    {
        for (const auto& entry: m_entries) {
            if (entry.name == name) {
                return entry.instance;
            }
        }
        return nullptr;
    }

    [[nodiscard]] void* find_capability(std::uint32_t capability) const noexcept
    {
        for (const auto& entry: m_entries) {
            if (auto found = entry.interfaces.find(capability); found != entry.interfaces.end()) {
                return found->second;
            }
        }
        return nullptr;
    }

    [[nodiscard]] std::vector<void*> all_with_capability(std::uint32_t capability) const
    {
        std::vector<void*> result;
        for (const auto& entry: m_entries) {
            if (auto found = entry.interfaces.find(capability); found != entry.interfaces.end()) {
                result.push_back(found->second);
            }
        }
        return result;
    }

private:
    PluginRegister() = default;

    std::vector<PluginEntry> m_entries{};
};

} // namespace plugin

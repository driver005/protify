export module plugin_register;

import std;

export namespace plugin {

/**
 * @brief One loaded plugin in the process-wide register.
 * @note `instance` is the type-erased object; handles hide behind capability bits.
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
 * @warning No mutex: mutate only at startup or shutdown, never while serving requests.
 */
class PluginRegister
{
public:
    /** @brief Hands out the one register, created on first call. */
    static PluginRegister& instance()
    {
        static PluginRegister registry;
        return registry;
    }

    PluginRegister(const PluginRegister&) = delete;
    PluginRegister& operator=(const PluginRegister&) = delete;
    PluginRegister(PluginRegister&&) = delete;
    PluginRegister& operator=(PluginRegister&&) = delete;

    /** @brief Adds or replaces a plugin entry by name. */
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

    /** @brief Drops the entry with this name, if any. */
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

    /** @brief Wipes every entry; use at shutdown, not mid-request. */
    void clear() noexcept
    {
        m_entries.clear();
    }

    /** @brief Points a capability bit at a plugin's interface handle. */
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

    /** @brief Read-only view of every registered plugin. */
    [[nodiscard]] std::span<const PluginEntry> entries() const noexcept
    {
        return m_entries;
    }

    /** @brief Finds a plugin's raw instance by name. */
    [[nodiscard]] void* find(std::string_view name) const noexcept
    {
        for (const auto& entry: m_entries) {
            if (entry.name == name) {
                return entry.instance;
            }
        }
        return nullptr;
    }

    /** @brief Finds the first interface handle for a capability. */
    [[nodiscard]] void* find_capability(std::uint32_t capability) const noexcept
    {
        for (const auto& entry: m_entries) {
            if (auto found = entry.interfaces.find(capability); found != entry.interfaces.end()) {
                return found->second;
            }
        }
        return nullptr;
    }

    /** @brief Collects every interface handle for a capability. */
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
    /** @brief Private: this register is a singleton reached through `instance()`. */
    PluginRegister() = default;

    std::vector<PluginEntry> m_entries{};
};

} // namespace plugin

module;

#include <congelado/c_plugin.h>
#include <cstdio>

export module plugin_runtime;

import std;
import plugin_loader;
import plugin_host_services;
import plugin_register;
import interfaces;
import serde_runtime;
import config;

export namespace plugin {

class PluginInfo
{
public:
    std::string stem{};
    std::string path{};
    std::string name{};
    std::string version{};
    std::uint32_t capabilities{0};
};

/** @brief Owns loaded plugin instances and drives their ABI lifecycle. */
class PluginRuntime
{
public:
    PluginRuntime(HostServices& host, config::Config config, serde::SerdeRuntime& serde_runtime) :
        m_host{&host},
        m_config{std::move(config)},
        m_serde_runtime{serde_runtime}
    {
    }

    PluginRuntime(const PluginRuntime&) = delete;
    PluginRuntime& operator=(const PluginRuntime&) = delete;

    ~PluginRuntime()
    {
        shutdown();
    }

    std::size_t load_directory(const std::filesystem::path& directory, bool recursive = true)
    {
        std::error_code error;
        if (!std::filesystem::exists(directory, error)) {
            return 0;
        }

        std::vector<std::filesystem::path> paths;
        if (recursive) {
            for (const auto& entry:
                 std::filesystem::recursive_directory_iterator(directory, error)) {
                if (entry.is_regular_file() && is_shared_library(entry.path())) {
                    paths.push_back(entry.path());
                }
            }
        } else {
            for (const auto& entry: std::filesystem::directory_iterator(directory, error)) {
                if (entry.is_regular_file() && is_shared_library(entry.path())) {
                    paths.push_back(entry.path());
                }
            }
        }
        std::ranges::sort(paths);

        std::size_t loaded = 0;
        std::erase_if(
            paths,
            [](const std::filesystem::path& path)
            {
                const std::string text = path.string();
                return text.find(".runfiles") != std::string::npos ||
                       text.find("_solib") != std::string::npos ||
                       text.find("/external/") != std::string::npos;
            }
        );

        for (const auto& path: paths) {
            PluginLoader loader{path.string()};
            if (!loader.loaded()) {
                std::println(stderr, "[plugin] skip '{}': {}", path.string(), loader.error());
                continue;
            }
            m_plugins.push_back(
                PluginInfo{
                    .stem = std::string{loader.stem()},
                    .path = path.string(),
                    .name = std::string{loader.name()},
                    .version = std::string{loader.version()},
                    .capabilities = loader.capabilities(),
                }
            );
            m_loaded.push_back(
                std::make_unique<Loaded>(Loaded{
                    .loader = std::move(loader),
                })
            );
            ++loaded;
        }
        return loaded;
    }

    bool start()
    {
        if (m_started) {
            return true;
        }
        if (m_host == nullptr) {
            return false;
        }

        for (std::size_t i = 0; i < m_loaded.size(); ++i) {
            auto& loaded = *m_loaded[i];
            const auto* vtable = loaded.loader.vtable();
            if (vtable == nullptr) {
                continue;
            }
            auto config = make_config(m_plugins[i]);
            loaded.instance =
                vtable->create(m_host->vtable(), config.has_value() ? &*config : nullptr);
            if (loaded.instance == nullptr) {
                std::println(stderr, "[plugin] create failed for '{}'", m_plugins[i].stem);
                continue;
            }
            register_loaded(m_plugins[i], loaded);
        }

        for (std::size_t i = 0; i < m_loaded.size(); ++i) {
            if ((m_plugins[i].capabilities & CONGELADO_CAP_SERDE) == 0) {
                continue;
            }

            auto* handle = interface_handle(*m_loaded[i]);
            if (handle == nullptr) {
                continue;
            }

            auto* format = static_cast<interfaces::ISerdeFormat*>(handle);
            if (!m_serde_runtime.add(*format, format->type_mapping(), nullptr)) {
                std::println(
                    stderr,
                    "[plugin] duplicate serde content-type '{}'",
                    format->content_type()
                );
                return false;
            }
        }

        if (auto* database = handle(CAP_DATABASE); database != nullptr) {
            m_host->bind_handle(SERVICE_DATABASE, database);
        }

        // Route-registering plugins must run before protocol plugins, because the
        // HTTP/2 plugin builds its route table during on_ready().
        for (const bool protocol_pass: {false, true}) {
            for (std::size_t i = 0; i < m_loaded.size(); ++i) {
                auto& loaded = *m_loaded[i];
                if (loaded.instance == nullptr) {
                    continue;
                }
                const bool is_protocol = (m_plugins[i].capabilities & CONGELADO_CAP_PROTOCOL) != 0;
                if (is_protocol != protocol_pass) {
                    continue;
                }
                if (loaded.loader.vtable()->on_ready(loaded.instance) != 0) {
                    std::println(stderr, "[plugin] on_ready failed for '{}'", m_plugins[i].stem);
                }
            }
        }

        m_started = true;
        return true;
    }

    void shutdown() noexcept
    {
        if (m_shutdown_done) {
            return;
        }
        m_shutdown_done = true;

        for (auto it = m_loaded.rbegin(); it != m_loaded.rend(); ++it) {
            auto& loaded = **it;
            if (loaded.instance != nullptr && loaded.loader.vtable() != nullptr) {
                loaded.loader.vtable()->on_shutdown(loaded.instance);
            }
        }
        m_host->bind_handle(SERVICE_DATABASE, nullptr);
        m_serde_runtime.clear();

        for (std::size_t i = m_loaded.size(); i-- > 0;) {
            auto& loaded = *m_loaded[i];
            if (loaded.instance != nullptr && loaded.loader.vtable() != nullptr) {
                PluginRegister::instance().remove(m_plugins[i].name);
                loaded.loader.vtable()->destroy(loaded.instance);
                loaded.instance = nullptr;
            }
        }
        PluginRegister::instance().clear();
    }

    [[nodiscard]] std::span<const PluginInfo> plugins() const noexcept
    {
        return m_plugins;
    }

    [[nodiscard]] std::size_t size() const noexcept
    {
        return m_plugins.size();
    }

    [[nodiscard]] bool started() const noexcept
    {
        return m_started;
    }

    [[nodiscard]] void* handle(std::uint32_t capability) const
    {
        for (std::size_t i = 0; i < m_loaded.size(); ++i) {
            if ((m_plugins[i].capabilities & capability) == 0) {
                continue;
            }
            auto& loaded = *m_loaded[i];
            if (loaded.instance == nullptr || loaded.loader.vtable() == nullptr) {
                continue;
            }
            CongeladoValue out{};
            if (loaded.loader.vtable()->call(loaded.instance, 0, nullptr, 0, &out) == 0 &&
                out.tag == CONGELADO_VALUE_HANDLE) {
                return out.ptr;
            }
        }
        return nullptr;
    }

    [[nodiscard]] std::int32_t call(
        std::string_view stem,
        std::uint32_t operation,
        const CongeladoValue* args,
        std::size_t arg_count,
        CongeladoValue* out
    ) const
    {
        for (std::size_t i = 0; i < m_loaded.size(); ++i) {
            if (m_plugins[i].stem != stem) {
                continue;
            }
            auto& loaded = *m_loaded[i];
            if (loaded.instance == nullptr || loaded.loader.vtable() == nullptr) {
                return -1;
            }
            return loaded.loader.vtable()->call(loaded.instance, operation, args, arg_count, out);
        }
        return -1;
    }

private:
    class Loaded
    {
    public:
        PluginLoader loader;
        void* instance{nullptr};
    };

    /** @brief Asks the plugin ABI operation 0 for its capability handle. */
    [[nodiscard]] static void* interface_handle(const Loaded& loaded)
    {
        if (loaded.instance == nullptr || loaded.loader.vtable() == nullptr) {
            return nullptr;
        }
        CongeladoValue out{};
        if (loaded.loader.vtable()->call(loaded.instance, 0, nullptr, 0, &out) == 0 &&
            out.tag == CONGELADO_VALUE_HANDLE) {
            return out.ptr;
        }
        return nullptr;
    }

    /**
     * @brief Publishes a created plugin in the process-wide `PluginRegister`.
     * @note ABI operation 0 supplies the capability handle, pointer fixups stay inside.
     * @note Plugins without an interface are registered with their raw instance.
     */
    static void register_loaded(const PluginInfo& info, Loaded& loaded)
    {
        if (loaded.instance == nullptr) {
            return;
        }

        void* handle = interface_handle(loaded);
        if (handle == nullptr) {
            handle = loaded.instance;
        }

        PluginEntry entry{};
        entry.name = info.name.empty() ? info.stem : info.name;
        entry.version = info.version;
        entry.capabilities = info.capabilities;
        entry.instance = loaded.instance;
        for (std::uint32_t bit = 1; bit != 0; bit <<= 1) {
            if ((info.capabilities & bit) != 0) {
                entry.interfaces[bit] = handle;
            }
        }
        PluginRegister::instance().add(std::move(entry));
    }

    /** @brief Whether `path` carries a `.so`, `.dylib`, or `.dll` extension. */
    [[nodiscard]] static bool is_shared_library(const std::filesystem::path& path)
    {
        const auto extension = path.extension().string();
        return extension == ".so" || extension == ".dylib" || extension == ".dll";
    }

    /**
     * @brief Maps a plugin's configured fields into the ABI's string array.
     * @warning Returned pointers alias the mutable scratch buffers, valid until the next call.
     * @param info the plugin whose config section is looked up.
     * @return the populated config, or `nullopt` when the plugin has no configured fields.
     */
    [[nodiscard]] std::optional<CongeladoConfig> make_config(const PluginInfo& info) const
    {
        const auto& plugins = m_config.get_plugins();
        auto found = plugins.find(info.name);
        if (found == plugins.end()) {
            found = plugins.find(info.stem);
        }
        if (found == plugins.end() || found->second.get_fields().empty()) {
            return std::nullopt;
        }

        const auto& fields = found->second.get_fields();
        m_config_keys.clear();
        m_config_values.clear();
        m_config_entries.clear();
        m_config_keys.reserve(fields.size());
        m_config_values.reserve(fields.size());
        m_config_entries.reserve(fields.size() * 2);
        for (const auto& [key, value]: fields) {
            m_config_keys.push_back(key);
            m_config_values.push_back(value);
        }
        for (std::size_t i = 0; i < m_config_keys.size(); ++i) {
            m_config_entries.push_back(
                CongeladoStr{m_config_keys[i].data(), m_config_keys[i].size()}
            );
            m_config_entries.push_back(
                CongeladoStr{m_config_values[i].data(), m_config_values[i].size()}
            );
        }
        return CongeladoConfig{m_config_entries.data(), m_config_entries.size()};
    }

    HostServices* m_host{nullptr};
    config::Config m_config{};
    std::vector<std::unique_ptr<Loaded>> m_loaded{};
    std::vector<PluginInfo> m_plugins{};
    mutable std::vector<std::string> m_config_keys{};
    mutable std::vector<std::string> m_config_values{};
    mutable std::vector<CongeladoStr> m_config_entries{};
    serde::SerdeRuntime& m_serde_runtime;
    bool m_started{false};
    bool m_shutdown_done{false};
};

} // namespace plugin

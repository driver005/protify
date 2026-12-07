module;

#include <congelado/c_plugin.h>
#include <dylib.hpp>

export module plugin_loader;

import std;

export namespace plugin {

namespace detail {

/**
 * @brief Process-lifetime hold on every plugin library that was successfully dlopen()ed.
 * @note Deliberately never cleared. Plugin .so files hand the host C++ objects whose destructors
 * and type-erased manager thunks live inside the plugin image (contract worker/releaser
 * `std::function`s, vtables, RTTI). `dlclose()` at loader destruction unmaps that code while
 * `ContractGroup`, the thread pool and friends are still alive holding it, which segfaults in
 * teardown. Keeping the image mapped until process exit is the standard plugin-host trade-off.
 * @return the live library registry.
 */
inline std::vector<std::shared_ptr<dylib::library>>& retained_libraries()
{
    static auto* libraries = new std::vector<std::shared_ptr<dylib::library>>();
    return *libraries;
}

} // namespace detail

/** @brief Loads a plugin shared library through the single C vtable entrypoint. */
class PluginLoader
{
public:
    explicit PluginLoader(std::string path) :
        m_path{std::move(path)}
    {
        try {
            auto library = std::make_shared<dylib::library>(
                m_path,
                dylib::decorations::none()
            );
            using Entry = const CongeladoPluginVTable*(std::uint32_t);
            auto* entry = library->get_function<Entry>("congelado_plugin_entry");
            const CongeladoPluginVTable* vtable = entry(CONGELADO_PLUGIN_ABI_VERSION);
            if (vtable == nullptr ||
                vtable->abi_version != CONGELADO_PLUGIN_ABI_VERSION ||
                vtable->struct_size < sizeof(CongeladoPluginVTable)) {
                m_error = "plugin ABI mismatch";
                return;
            }
            m_vtable = vtable;
            // Retain the image for the process lifetime before handing the loader its handle —
            // see retained_libraries() for why it must never be dlclose()d early.
            detail::retained_libraries().push_back(library);
            m_library = std::move(library);
            cache_metadata();
        } catch (const std::exception& error) {
            m_error = error.what();
        }
    }

    PluginLoader(const PluginLoader&) = delete;
    PluginLoader& operator=(const PluginLoader&) = delete;
    PluginLoader(PluginLoader&&) noexcept = default;
    PluginLoader& operator=(PluginLoader&&) noexcept = default;

    [[nodiscard]] const CongeladoPluginVTable* vtable() const noexcept
    {
        return m_vtable;
    }

    [[nodiscard]] bool loaded() const noexcept
    {
        return m_vtable != nullptr;
    }

    [[nodiscard]] const std::string& path() const noexcept
    {
        return m_path;
    }

    [[nodiscard]] const std::string& error() const noexcept
    {
        return m_error;
    }

    [[nodiscard]] std::string_view name() const noexcept
    {
        return m_name;
    }

    [[nodiscard]] std::string_view version() const noexcept
    {
        return m_version;
    }

    [[nodiscard]] std::uint32_t capabilities() const noexcept
    {
        return m_capabilities;
    }

    [[nodiscard]] std::string_view stem() const noexcept
    {
        return m_stem;
    }

private:
    void cache_metadata()
    {
        const CongeladoStr NAME = m_vtable->name();
        const CongeladoStr VERSION = m_vtable->version();
        m_name.assign(NAME.data, NAME.size);
        m_version.assign(VERSION.data, VERSION.size);
        m_capabilities = m_vtable->capabilities();

        m_stem = std::filesystem::path{m_path}.stem().string();
        if (m_stem.starts_with("lib")) {
            m_stem.erase(0, 3);
        }
    }

    std::string m_path{};
    std::string m_error{};
    std::string m_name{};
    std::string m_version{};
    std::string m_stem{};
    std::uint32_t m_capabilities{0};
    std::shared_ptr<dylib::library> m_library{};
    const CongeladoPluginVTable* m_vtable{nullptr};
};

} // namespace plugin

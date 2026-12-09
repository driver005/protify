// NOLINTBEGIN
#pragma once
#include <congelado/c_plugin.h>
#include <cstddef>
#include <cstdint>
#include <string_view>

// C++ authoring surface implemented by plugins. This header is compiled into
// every plugin translation unit (it is deliberately header-only): the inline
// virtuals, vtable and RTTI then live inside the plugin's own .so, so dlopen()
// never needs the host to export any C++ symbol. The ABI itself stays plain C.

namespace plugin {

/** @brief C++ authoring surface plugins implement; the ABI itself remains plain C. */
class CppPlugin
{
public:
    virtual ~CppPlugin() = default;

    [[nodiscard]] virtual std::string_view name() const = 0;
    [[nodiscard]] virtual std::string_view version() const = 0;

    [[nodiscard]] virtual std::uint32_t capabilities() const noexcept
    {
        return 0;
    }

    virtual void attach(const CongeladoHostVTable* host)
    {
        m_host = host;
    }

    virtual void configure(const CongeladoConfig* config)
    {
        (void)config;
    }

    [[nodiscard]] const CongeladoHostVTable* host() const noexcept
    {
        return m_host;
    }

    virtual std::int32_t on_ready()
    {
        return 0;
    }

    virtual void on_shutdown() {}

    virtual std::int32_t call(
        std::uint32_t operation,
        const CongeladoValue* args,
        std::size_t arg_count,
        CongeladoValue* out
    )
    {
        (void)operation;
        (void)args;
        (void)arg_count;
        (void)out;
        return 0;
    }

private:
    const CongeladoHostVTable* m_host{nullptr};
};

/** @brief Generates the storage and C entrypoint for a CppPlugin subclass. */
template<class T>
class CppPluginVTable
{
public:
    static const CongeladoPluginVTable* entry()
    {
        static const CongeladoPluginVTable TABLE{
            .abi_version = CONGELADO_PLUGIN_ABI_VERSION,
            .struct_size = sizeof(CongeladoPluginVTable),
            .name = &name,
            .version = &version,
            .capabilities = &capabilities,
            .create = &create,
            .destroy = &destroy,
            .on_ready = &on_ready,
            .on_shutdown = &on_shutdown,
            .call = &call,
        };
        return &TABLE;
    }

private:
    /** @brief Vtable trampoline returning the plugin's declared name. */
    static CongeladoStr name()
    {
        const auto value = T::plugin_name();
        return CongeladoStr{value.data(), value.size()};
    }

    /** @brief Vtable trampoline returning the plugin's declared version. */
    static CongeladoStr version()
    {
        const auto value = T::plugin_version();
        return CongeladoStr{value.data(), value.size()};
    }

    /** @brief Vtable trampoline forwarding `T::plugin_capabilities()`. */
    static std::uint32_t capabilities()
    {
        return T::plugin_capabilities();
    }

    /** @brief Constructs and configures a `T`; returns nullptr if it throws. */
    static void* create(const CongeladoHostVTable* host, const CongeladoConfig* config)
    {
        try {
            auto* instance = new T{};
            instance->attach(host);
            instance->configure(config);
            return instance;
        } catch (...) {
            return nullptr;
        }
    }

    /** @brief Destroys an instance previously produced by `create`. */
    static void destroy(void* instance)
    {
        delete static_cast<T*>(instance);
    }

    /** @brief Trampoline into `T::on_ready`; -1 on a null instance or a thrown exception. */
    static std::int32_t on_ready(void* instance)
    {
        if (instance == nullptr) {
            return -1;
        }
        try {
            return static_cast<T*>(instance)->on_ready();
        } catch (...) {
            return -1;
        }
    }

    /** @brief Trampoline into `T::on_shutdown`, swallowing any exception. */
    static void on_shutdown(void* instance)
    {
        if (instance == nullptr) {
            return;
        }
        try {
            static_cast<T*>(instance)->on_shutdown();
        } catch (...) {
        }
    }

    /** @brief Trampoline into `T::call`; -1 on a null instance or a thrown exception. */
    static std::int32_t call(
        void* instance,
        std::uint32_t operation,
        const CongeladoValue* args,
        std::size_t arg_count,
        CongeladoValue* out
    )
    {
        if (instance == nullptr) {
            return -1;
        }
        try {
            return static_cast<T*>(instance)->call(operation, args, arg_count, out);
        } catch (...) {
            return -1;
        }
    }
};

} // namespace plugin

#define CONGELADO_CPP_PLUGIN(T)                                                                    \
    extern "C" const CongeladoPluginVTable* congelado_plugin_entry(std::uint32_t host_abi_version) \
    {                                                                                              \
        return host_abi_version == CONGELADO_PLUGIN_ABI_VERSION                                    \
                   ? plugin::CppPluginVTable<T>::entry()                                           \
                   : nullptr;                                                                      \
    }
// NOLINTEND

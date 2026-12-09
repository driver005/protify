module;

#include <congelado/c_plugin.h>

export module plugin_host_services;

import std;

export namespace plugin {

/** @brief C-facing host service router for the new plugin ABI. */
class HostServices
{
public:
    using Handler = std::function<std::int32_t(
        std::uint32_t service,
        std::uint32_t operation,
        const CongeladoValue* args,
        std::size_t arg_count,
        CongeladoValue* out
    )>;

    void bind(std::uint32_t service, Handler handler)
    {
        m_handlers.insert_or_assign(service, std::move(handler));
    }

    /** @brief Binds a service to a raw typed handle returned to plugins. */
    void bind_handle(std::uint32_t service, void* handle)
    {
        bind(
            service,
            [handle](
                std::uint32_t,
                std::uint32_t,
                const CongeladoValue*,
                std::size_t,
                CongeladoValue* out
            )
            {
                if (out == nullptr) {
                    return -1;
                }
                out->tag = CONGELADO_VALUE_HANDLE;
                out->ptr = handle;
                return 0;
            }
        );
    }

    [[nodiscard]] const CongeladoHostVTable* vtable()
    {
        m_vtable = CongeladoHostVTable{
            .abi_version = CONGELADO_PLUGIN_ABI_VERSION,
            .struct_size = sizeof(CongeladoHostVTable),
            .alloc = &alloc,
            .free = &free,
            .log = &log,
            .schedule = &schedule,
            .service_call = &service_call,
            .ctx = this,
        };
        return &m_vtable;
    }

    std::int32_t dispatch(
        std::uint32_t service,
        std::uint32_t operation,
        const CongeladoValue* args,
        std::size_t arg_count,
        CongeladoValue* out
    )
    {
        const auto found = m_handlers.find(service);
        if (found == m_handlers.end()) {
            return -1;
        }
        return found->second(service, operation, args, arg_count, out);
    }

private:
    /** @brief Allocates `size` bytes for buffers handed to plugins. */
    static void* alloc(std::size_t size)
    {
        return std::malloc(size);
    }

    /** @brief Frees a buffer previously handed out by `alloc`. */
    static void free(void* ptr)
    {
        std::free(ptr);
    }

    /** @brief Forwards a plugin log line to the host log handler, if one is set. */
    static void log(void* ctx, std::int32_t level, CongeladoStr message)
    {
        auto* self = static_cast<HostServices*>(ctx);
        if (self->m_log) {
            self->m_log(level, std::string_view{message.data, message.size});
        }
    }

    /** @brief Invokes the host schedule handler, if one is set. */
    static void schedule(void* ctx)
    {
        auto* self = static_cast<HostServices*>(ctx);
        if (self->m_schedule) {
            self->m_schedule();
        }
    }

    /** @brief Vtable entry that forwards a service call to `dispatch`. */
    static std::int32_t service_call(
        void* ctx,
        std::uint32_t service,
        std::uint32_t operation,
        const CongeladoValue* args,
        std::size_t arg_count,
        CongeladoValue* out
    )
    {
        return static_cast<HostServices*>(ctx)->dispatch(service, operation, args, arg_count, out);
    }

public:
    using LogHandler = std::function<void(std::int32_t, std::string_view)>;
    using ScheduleHandler = std::function<void()>;

    void set_log(LogHandler handler)
    {
        m_log = std::move(handler);
    }

    void set_schedule(ScheduleHandler handler)
    {
        m_schedule = std::move(handler);
    }

private:
    std::map<std::uint32_t, Handler> m_handlers;
    LogHandler m_log;
    ScheduleHandler m_schedule;
    CongeladoHostVTable m_vtable{};
};

} // namespace plugin

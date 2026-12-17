export module shared:handler_controller;

import std;
import :handler_types;
import :handler_template;

export namespace shared {

template<typename T, typename... OptionalArgs>
concept HandlerController =
    requires(T controller, std::uint32_t identifier) {
        { controller.schedule(identifier) } -> std::same_as<void>;
        { controller.deschedule(identifier) } -> std::same_as<void>;
        { controller.release(identifier) } -> std::same_as<void>;
    } &&
    requires(
        T controller,
        std::string_view name,
        shared::WorkerFunction work,
        shared::ReleaseFunction release,
        shared::ErrorHandler error,
        OptionalArgs... opt_args
    ) {
        { controller.create(name, work, release, error, opt_args...) } -> HandlerTemplate;
    };

} // namespace shared

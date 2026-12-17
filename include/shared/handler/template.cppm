export module shared:handler_template;

import std;

export namespace shared {

template<typename T>
concept HandlerTemplate = requires(T instance) {
    { instance.schedule() } -> std::same_as<void>;
    { instance.deschedule() } -> std::same_as<void>;
    { instance.release() } -> std::same_as<void>;
};

} // namespace shared

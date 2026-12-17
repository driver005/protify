export module shared:flow_base;

import std;
import :flow_types;
import :handler_controller;

export namespace shared {

template<typename T, typename Controller, typename Leverager>
concept FlowBase = HandlerController<Controller> &&
                   requires(ReadCallback&& on_read, Leverager& leverager, Controller controller) {
                       T{std::move(on_read), leverager, controller};
                   } && requires(T instance, int descriptor) {
                       { instance.on_send(descriptor) } -> std::convertible_to<SendCallback>;
                   };

} // namespace shared

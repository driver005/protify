export module shared:flow_layer;

import std;
import :flow_types;

export namespace shared {

template<typename T>
concept FlowLayer = requires(SendCallback send, CloseCallback close) {
    { T(std::move(send), std::move(close)) };
} && requires(T instance) {
    { instance.on_read() } -> std::convertible_to<ReadCallback>;
};

} // namespace shared

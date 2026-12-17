module;
#include <ranges>
export module io_layer_http2:handshake_state;

import std;
import io_types;
import io_buffering;
import telemetry;
import :extension;
import :consts;
import :settings;
import :frame;


export namespace io::layer::http2 {

enum class HandshakeState : std::uint8_t
{
    AWAITING_PREFACE,
    PREFACE_RECEIVED,
    PREFACE_ERROR,
    COMPLETED
};

} // namespace io::layer::http2

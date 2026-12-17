module;
#include <cassert>
#include <cstdint>
#include <cstring>
export module io_quic:connection_state;

import std;

namespace quic {
export enum class ConnState : std::uint8_t
{
    Handshaking,
    Connected,
    Closing,
    Closed
};
} // namespace quic

export module io_extension_ping:action_kind;

import std;

export namespace io::extension::ping {

enum class ActionKind : std::uint8_t
{
    SEND_PING,
    SEND_GOAWAY
};

} // namespace io::extension::ping

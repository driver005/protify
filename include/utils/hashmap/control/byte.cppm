export module hashmap:control_byte;

import std;

export namespace hashmap::swiss {

enum class ControlByte : std::uint8_t
{
    EMPTY = 0xFF,
    DELETED = 0x7E,
    SENTINEL = 0xFE,
};

} // namespace hashmap::swiss

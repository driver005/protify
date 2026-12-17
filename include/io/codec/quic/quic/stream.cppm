module;
#include <cassert>
#include <cstdint>
#include <cstring>
export module io_quic:quic_stream;

import std;

namespace quic {
export struct QuicStream
{
    static constexpr bool is_uni(std::uint64_t streamId) noexcept
    {
        return (streamId & 0x2) != 0;
    }

    static constexpr bool is_bidi(std::uint64_t streamId) noexcept
    {
        return (streamId & 0x2) == 0;
    }
};
} // namespace quic

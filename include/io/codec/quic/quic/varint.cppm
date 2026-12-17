module;
#include <cassert>
#include <cstdint>
#include <cstring>
export module io_quic:quic_varint;

import std;
import :types_base;

namespace quic {
export struct QuicVarInt
{
    static constexpr std::size_t len(VarInt value) noexcept
    {
        // Cascading range checks, smallest width first — QUIC's 2-bit length tag maps straight
        // onto these four buckets (1/2/4/8 bytes), so whichever range `value` lands in decides the
        // width.
        if (value < (1ULL << 6)) {
            return 1;
        }
        if (value < (1ULL << 14)) {
            return 2;
        }
        if (value < (1ULL << 30)) {
            return 4;
        }
        return 8;
    }

    static constexpr std::size_t encode(std::byte* buf, VarInt value) noexcept
    {
        // 1-byte form — top two bits of the tag are 00, value fits straight in the low 6 bits.
        if (value < (1ULL << 6)) {
            buf[0] = static_cast<std::byte>(value);
            return 1;
        }
        // 2-byte form — tag 01 in the top bits of the first byte, value spread MSB-first.
        if (value < (1ULL << 14)) {
            buf[0] = static_cast<std::byte>(0x40 | (value >> 8));
            buf[1] = static_cast<std::byte>(value);
            return 2;
        }
        // 4-byte form — tag 10.
        if (value < (1ULL << 30)) {
            buf[0] = static_cast<std::byte>(0x80 | (value >> 24));
            buf[1] = static_cast<std::byte>(value >> 16);
            buf[2] = static_cast<std::byte>(value >> 8);
            buf[3] = static_cast<std::byte>(value);
            return 4;
        }
        // 8-byte form — tag 11, everything that didn't fit the smaller buckets lands here.
        buf[0] = static_cast<std::byte>(0xC0 | (value >> 56));
        buf[1] = static_cast<std::byte>(value >> 48);
        buf[2] = static_cast<std::byte>(value >> 40);
        buf[3] = static_cast<std::byte>(value >> 32);
        buf[4] = static_cast<std::byte>(value >> 24);
        buf[5] = static_cast<std::byte>(value >> 16);
        buf[6] = static_cast<std::byte>(value >> 8);
        buf[7] = static_cast<std::byte>(value);
        return 8;
    }

    static constexpr std::pair<VarInt, std::size_t>
    decode(const std::byte* buf, std::size_t len) noexcept
    {
        // Nothing to read at all — bail with the "invalid" sentinel {0, 0}.
        if (len == 0) {
            return {0, 0};
        }

        // Top two bits of the first byte are the length tag — decode straight into a byte count.
        auto first = static_cast<std::uint8_t>(buf[0]);
        std::size_t nbytes = 1U << (first >> 6);
        // Buffer got cut short before the full varint landed — same sentinel, no partial decode.
        if (len < nbytes) {
            return {0, 0};
        }

        // Low 6 bits of the first byte seed the value, then every following byte folds in
        // MSB-first.
        VarInt val = first & 0x3F;
        for (std::size_t i = 1; i < nbytes; ++i) {
            val = (val << 8) | static_cast<std::uint8_t>(buf[i]);
        }
        return {val, nbytes};
    }
};
} // namespace quic

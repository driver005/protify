module;
#include <cassert>
#include <cstdint>
#include <cstring>
export module io_quic:types_base;

import std;

namespace quic {
// ── Timestamp ─────────────────────────────────────────────────────────────────

export using Timestamp = std::uint64_t; // nanoseconds, monotonic
export constexpr Timestamp TS_INFINITE = std::numeric_limits<Timestamp>::max();

// ── VarInt (kept for QPACK and H3 frame parsing) ──────────────────────────────

export using VarInt = std::uint64_t;
export constexpr VarInt VARINT_MAX = (1ULL << 62) - 1;
} // namespace quic

export module router:consts;

import std;

export namespace router {

inline constexpr std::uint16_t NO_CHILDREN = 0xFF'FF;
/** @brief Per-method handler slot lanes; 0xFFFF marks a lane as unset. */
using HandlerMask = std::array<std::uint16_t, 16>;
inline constexpr HandlerMask
    HANDLER_MASK{0xFF'FF, 0xFF'FF, 0xFF'FF, 0xFF'FF, 0xFF'FF, 0xFF'FF, 0xFF'FF, 0xFF'FF};

} // namespace router

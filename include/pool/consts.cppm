export module pool:consts;

import std;

export namespace pool {

inline constexpr std::size_t MIN_SESSION_BUFFER_BYTES = 64;
inline constexpr std::size_t BUFFER_ALIGNMENT = 4;
inline constexpr double DEFAULT_FRACTION = 0.5;

} // namespace pool

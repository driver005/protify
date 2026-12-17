export module error:http_consts;

import std;

export namespace io::error::http {

inline constexpr std::uint32_t MAX_CONNECTED_STREAMS = (1U << 31) - 1; // 2147483647 (2^31 - 1)

} // namespace io::error::http

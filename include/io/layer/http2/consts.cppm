export module io_layer_http2:consts;

import std;
export namespace io::layer::http2 {

inline constexpr std::uint8_t HEADER_SIZE = 9;

// "PRI * HTTP/2.0\r\n\r\nSM\r\n\r\n"
// Ensure this is an array of std::byte
inline constexpr std::array<std::byte, 24> HTTP2_CONNECTION_PREFACE = []
{
    std::string_view sv = "PRI * HTTP/2.0\r\n\r\nSM\r\n\r\n";
    std::array<std::byte, 24> arr{};
    // Copy each char of the literal preface into the byte array one at a time — no
    // reinterpret_cast shortcuts here, keeps it constexpr-friendly, bet.
    for (std::size_t i = 0; i < 24; ++i) {
        arr[i] = static_cast<std::byte>(
            sv[i]
        ); // FIXME(clang-tidy): unchecked operator[], consider .at(); non-constant array index
    }
    return arr;
}();

inline constexpr std::uint32_t DEFAULT_INITIAL_WINDOW_SIZE = (1U << 16) - 1; // 65535 (2^16 - 1)
inline constexpr std::uint32_t MAX_INITIAL_WINDOW_SIZE = (1U << 31) - 1; // 2147483647 (2^31 - 1)

inline constexpr std::uint32_t MAX_CONNECTED_STREAMS = (1U << 31) - 1; // 2147483647 (2^31 - 1)

inline constexpr std::uint32_t DEFAULT_HEADER_TABLE_SIZE = 4'096;
inline constexpr std::uint32_t MIN_FRAME_SIZE = 1U << 14;       // 16384 (2^14)
inline constexpr std::uint32_t MAX_FRAME_SIZE = (1U << 24) - 1; // 16777215 (2^24 - 1)

// Hard cap on an inbound request body. Anything past this gets the stream reset instead of
// growing the request buffer until the process dies.
inline constexpr std::size_t MAX_REQUEST_BODY_BYTES = 16ULL * 1'024ULL * 1'024ULL; // 16 MiB

} // namespace io::layer::http2


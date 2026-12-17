module;
#include <cstddef>
#include <iterator>
#include <print>
#include <ranges>
#include <utility>
export module io_layer_http2:read_frame_header_adaptor;

import std;
import io_types;
import error;
import io_base_compressions;
import telemetry;
import shared;
import :consts;


export import :frame_header;
export namespace io::layer::http2 {

class ReadFrameHeaderAdaptor : public std::ranges::range_adaptor_closure<ReadFrameHeaderAdaptor>
{
public:
    /**
     * @brief Stores the local max frame size so `operator()` can reject oversized frames.
     * @param max_frame_size the local SETTINGS_MAX_FRAME_SIZE, checked against incoming lengths.
     */
    explicit constexpr ReadFrameHeaderAdaptor(std::uint32_t max_frame_size) :
        m_max_frame_size{max_frame_size}
    {
    }

    /**
     * @brief Parses the fixed 9-byte header off `data`, big-endian per RFC 9113 §4.1.
     * @warning Doesn't advance `data`; the caller must consume the 9 bytes afterwards.
     * @tparam R a viewable range of bytes to read the header from.
     * @param data the range to parse — needs at least `HEADER_SIZE` (9) bytes available.
     * @return the parsed header, stream id already masked to 31 bits.
     * @throws error::http::ConnectionError if `data` is short or the length is too large.
     */
    template<std::ranges::viewable_range R>
    FrameHeader<types::FrameRole::RECEIVER> operator()(R&& data) const
    {
        auto range = std::forward<R>(data);

        // Guard — need the full 9 fixed bytes before there's anything to parse at all.
        if (std::ranges::size(range) < HEADER_SIZE) {
            throw error::http::ConnectionError(
                error::http::Http2ErrorCode::FRAME_SIZE_ERROR,
                "Incomplete frame header"
            );
        }

        // First 3 bytes are the payload length.
        std::uint32_t len = range | std::views::take(3) |
                            io::shared_codec::endian::ReadBigEndianAdaptor<std::uint32_t>{};

        // Reject up front if the peer's declaring a frame bigger than we're willing to accept.
        if (len > m_max_frame_size) {
            // WIREDUMP (temporary): dump the 9 header bytes the parser choked on + the bad length.
            {
                std::string hex;
                std::size_t n = 0;
                for (auto b: range | std::views::take(16)) {
                    hex += std::format(
                        "{:02x} ",
                        static_cast<unsigned>(std::to_integer<std::uint8_t>(b))
                    );
                    ++n;
                }
                m_telemetry.warning(
                    "WIREDUMP",
                    "read-throw len={} max={} bytes[{}]: {}",
                    len,
                    m_max_frame_size,
                    n,
                    hex
                );
            }
            throw error::http::ConnectionError(
                error::http::Http2ErrorCode::FRAME_SIZE_ERROR,
                "FrameBuilder length exceeds SETTINGS_MAX_FRAME_SIZE"
            );
        }

        // Byte 3 is the type, byte 4 is the flags — straightforward single-byte reads.
        auto type = static_cast<types::FrameType>(
            range | std::views::drop(3) | std::views::take(1) |
            io::shared_codec::endian::ReadBigEndianAdaptor<std::uint8_t>{}
        );

        auto flags = range | std::views::drop(4) | std::views::take(1) |
                     io::shared_codec::endian::ReadBigEndianAdaptor<std::uint8_t>{};

        // Last 4 bytes are the stream id — mask off the reserved high bit same as everywhere else.
        std::uint32_t id =
            0x7F'FF'FF'FFU & (range | std::views::drop(5) | std::views::take(4) |
                              io::shared_codec::endian::ReadBigEndianAdaptor<std::uint32_t>{});

        return {len, type, flags, id};
    }

private:
    telemetry::TelemetryRef m_telemetry;
    std::uint32_t m_max_frame_size;
};

} // namespace io::layer::http2

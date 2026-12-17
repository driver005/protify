module;
#include <cstddef>
#include <iterator>
#include <print>
#include <ranges>
#include <utility>
export module io_layer_http2:read_window_increment_adaptor;

import std;
import io_types;
import error;
import io_base_compressions;
import telemetry;
import shared;
import :consts;


export namespace io::layer::http2 {

class ReadWindowIncrementAdaptor :
    public std::ranges::range_adaptor_closure<ReadWindowIncrementAdaptor>
{
public:
    /**
     * @brief Reads the 4-byte increment, masking the reserved high bit (RFC 9113 §6.9).
     * @tparam R a viewable range of at least 4 bytes.
     * @param range the WINDOW_UPDATE payload to read from.
     * @return the window increment, masked to 31 bits.
     * @throws error::http::ConnectionError if the increment is zero, which the spec forbids.
     */
    template<std::ranges::viewable_range R>
    std::uint32_t operator()(R&& range) const
    {
        // Decode the 4-byte increment, masking off the reserved high bit same as stream ids.
        std::uint32_t inc = (std::forward<R>(range) | std::views::take(4) |
                             io::shared_codec::endian::ReadBigEndianAdaptor{}) &
                            0x7F'FF'FF'FF;

        // A zero increment is explicitly illegal per spec — "don't actually update the window"
        // makes no sense for this frame type.
        if (inc == 0) {
            throw error::http::ConnectionError(
                error::http::Http2ErrorCode::PROTOCOL_ERROR,
                "WINDOW_UPDATE increment must be non-zero"
            );
        }

        return inc;
    }
};

} // namespace io::layer::http2

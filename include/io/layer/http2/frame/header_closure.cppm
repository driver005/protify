module;
#include <cstddef>
#include <iterator>
#include <print>
#include <ranges>
#include <utility>
export module io_layer_http2:frame_header_closure_adaptor;

import std;
import io_types;
import error;
import io_base_compressions;
import telemetry;
import shared;
import :consts;


export namespace io::layer::http2 {

class FrameHeaderClosureAdaptor :
    public std::ranges::range_adaptor_closure<FrameHeaderClosureAdaptor>
{
public:
    /**
     * @brief Stores the four header fields to write, masking the stream id up front.
     * @param length the payload length to encode.
     * @param type the frame type to encode.
     * @param flags the flags byte to encode.
     * @param stream_id the stream id to encode, masked to 31 bits here.
     */
    explicit constexpr FrameHeaderClosureAdaptor(
        std::uint32_t length,
        types::FrameType type,
        std::uint8_t flags,
        std::uint32_t stream_id
    ) noexcept :
        m_length{length},
        m_type{type},
        m_flags{flags},
        m_clean_stream_id{stream_id & 0x7F'FF'FF'FF}
    {
    }

    /**
     * @brief Appends the 9-byte header to `range`, big-endian per RFC 9113 §4.1.
     * @tparam R a viewable range this appends the header bytes onto.
     * @param range the range to append the encoded header onto.
     * @return the range with the 9 header bytes appended.
     */
    template<std::ranges::viewable_range R>
    [[nodiscard]] constexpr auto operator()(R&& range) const
    {
        return std::forward<R>(range) |
               (io::shared_codec::endian::WriteBigEndianAdaptor<std::uint32_t>{m_length} |
                std::views::drop(1)) |
               io::shared_codec::endian::WriteBigEndianAdaptor<std::uint8_t>{
                   std::to_underlying(m_type)
               } |
               io::shared_codec::endian::WriteBigEndianAdaptor<std::uint8_t>{m_flags} |
               io::shared_codec::endian::WriteBigEndianAdaptor<std::uint32_t>{m_clean_stream_id};
    }

private:
    std::uint32_t m_length;
    types::FrameType m_type;
    std::uint8_t m_flags;
    std::uint32_t m_clean_stream_id;
};

} // namespace io::layer::http2

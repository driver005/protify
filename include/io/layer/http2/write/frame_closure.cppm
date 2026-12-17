module;
#include <cstddef>
#include <iterator>
#include <print>
#include <ranges>
#include <utility>
export module io_layer_http2:write_frame_closure_adapter;

import std;
import io_types;
import error;
import io_base_compressions;
import telemetry;
import shared;
import :consts;


export import :frame_header_closure_adaptor;
export namespace io::layer::http2 {

class WriteFrameClosureAdapter : public std::ranges::range_adaptor_closure<WriteFrameClosureAdapter>
{
public:
    /**
     * @brief Stores everything needed to chunk a payload and head each slice.
     * @param stream_id the stream id every emitted frame header carries.
     * @param type the frame type; HEADERS chunks past the first flip to CONTINUATION.
     * @param flags base flags applied to every chunk.
     * @param max_frame_size the slice size each payload chunk gets capped to.
     * @param end_stream_after_data true to suppress auto END_STREAM on the last DATA chunk.
     * @param no_data true and `type` is HEADERS: END_STREAM goes on the last HEADERS chunk.
     */
    explicit constexpr WriteFrameClosureAdapter(
        std::uint32_t stream_id,
        types::FrameType type,
        std::uint8_t flags,
        std::size_t max_frame_size,
        bool end_stream_after_data = false,
        bool no_data = false
    ) :
        m_stream_id{stream_id},
        m_type{type},
        m_flags{flags},
        m_max_frame_size{max_frame_size},
        m_end_stream_after_data{end_stream_after_data},
        m_no_data{no_data}
    {
    }

    /**
     * @brief Chunks `range` and emits a framed HTTP/2 frame per slice.
     * @warning Empty input still yields one frame; without that clamp the stream never closes.
     * @tparam R a viewable range of bytes to chunk and frame.
     * @param range the payload bytes to split across one or more frames.
     * @return a lazily joined view of every emitted frame's bytes.
     */
    template<std::ranges::viewable_range R>
    auto operator()(R&& range) const
    {
        auto data = std::views::all(std::forward<R>(range));

        // Figure out how many max_frame_size-sized slices this payload splits into.
        const std::size_t TOTAL_LENGTH = std::ranges::distance(data);
        const std::size_t SLICE_SIZE = std::min(m_max_frame_size, TOTAL_LENGTH);

        // Clamped to at least 1 — an empty body/header-block still needs one frame to carry
        // END_STREAM/END_HEADERS, otherwise the peer never sees stream closure.
        const std::size_t TOTAL_CHUNKS =
            TOTAL_LENGTH == 0 ? 1 : (TOTAL_LENGTH + SLICE_SIZE - 1) / SLICE_SIZE;

        // Lazily slice the payload into `total_chunks` windows of `slice_size` bytes each.
        auto chunked = std::views::iota(0UZ, TOTAL_CHUNKS) |
                       std::views::transform(
                           [data, SLICE_SIZE](std::size_t chunk_idx)
                           {
                               return data | std::views::drop(chunk_idx * SLICE_SIZE) |
                                      std::views::take(SLICE_SIZE);
                           }
                       );

        // Unified pipeline
        return chunked | std::views::enumerate |
               std::views::transform(
                   [self = *this, TOTAL_CHUNKS](auto&& entry)
                   {
                       auto [idx, chunk] = entry;
                       const auto CHUNK_IDX = static_cast<std::size_t>(idx);

                       auto type = self.m_type;
                       std::uint8_t flags = self.m_flags;

                       const bool IS_LAST = (CHUNK_IDX == TOTAL_CHUNKS - 1);

                       // HEADERS chunks past the first flip to CONTINUATION; only the last chunk of
                       // either gets END_HEADERS (and END_STREAM too if there's no body coming).
                       if (type == types::FrameType::HEADERS) {
                           if (IS_LAST) {
                               flags |= types::Flags::END_HEADERS;
                               if (self.m_no_data) {
                                   flags |= types::Flags::END_STREAM;
                               }
                           }
                           if (CHUNK_IDX != 0) {
                               type = types::FrameType::CONTINUATION;
                           }
                       } else if (
                           type == types::FrameType::DATA && IS_LAST &&
                           !self.m_end_stream_after_data
                       ) {
                           // Last DATA chunk closes the stream, unless a separate empty DATA frame
                           // is going to carry END_STREAM instead.
                           flags |= types::Flags::END_STREAM;
                       }

                       // Prepend the header for this chunk, then the chunk's own bytes.
                       return std::views::concat(
                           std::views::empty<std::byte> |
                               FrameHeaderClosureAdaptor{
                                   static_cast<std::uint32_t>(std::ranges::distance(chunk)),
                                   type,
                                   flags,
                                   self.m_stream_id
                               },
                           chunk
                       );
                   }
               ) |
               std::views::join;
    }

private:
    std::uint32_t m_stream_id;
    types::FrameType m_type;
    std::uint8_t m_flags;
    std::size_t m_max_frame_size;
    bool m_end_stream_after_data;
    bool m_no_data;
};

} // namespace io::layer::http2

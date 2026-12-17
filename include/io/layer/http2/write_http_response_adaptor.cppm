module;
#include <cassert>
#include <ranges>
export module io_layer_http2:write_http_response_adaptor;

import std;
import io_types;
import hashmap;
import shared;
import interfaces;
import io_base_compressions;
import io_buffering;
import interfaces;
import :frame;


export import :http_response;
export namespace io::layer::http2 {

class WriteHttpResponseAdaptor : public std::ranges::range_adaptor_closure<WriteHttpResponseAdaptor>
{
public:
    /**
     * @brief Stores the response, HPACK table, and frame-chunking config to encode with.
     * @warning All references; the caller must outlive this adaptor.
     * @param res the response to encode.
     * @param table the HPACK dynamic table to encode header field references against.
     * @param max_frame_size the slice size for header block and body payload chunks.
     * @param flags base flags applied to the DATA frame(s) when the body is non-empty.
     */
    explicit constexpr WriteHttpResponseAdaptor(
        HttpResponse& res,
        codec::hpack::HPackTable& table,
        std::size_t max_frame_size,
        std::uint8_t flags = 0
    ) :
        m_res{res},
        m_table{table},
        m_max_frame_size{max_frame_size},
        m_flags{flags}
    {
    }

    /**
     * @brief Encodes the response onto `output`: HPACK headers, then body frames.
     * @warning Same flush shape as the request side: first flush HEADERS, later ones CONTINUATION.
     * @note Declared `auto` but never returns — resolves to `void`; work happens in place.
     * @tparam R a viewable range this appends the encoded response bytes onto.
     * @param output the range to append the encoded response onto — mutated in place.
     */
    // FIXME(clang-tidy): cppcoreguidelines-missing-std-forward — `output` is mutated in place via
    // append_range() throughout this function, never forwarded on to another function, so
    // std::forward would be a no-op here.
    template<std::ranges::viewable_range R>
    auto operator()(R&& output) const
    { // NOLINT(cppcoreguidelines-missing-std-forward) — signature must match every override for
      // virtual dispatch
        const auto STREAM_ID = m_res.get().get_stream_id();
        auto header_entries = m_res.get().get_headers();

        // First encoder flush emits HEADERS, every one after that flips to CONTINUATION.
        bool first_frame = true;

        // Run the headers through HPACK — the encoder decides chunk boundaries and calls back
        // once per chunk, each callback writing that chunk's frame header + bytes straight
        // onto output.
        codec::hpack::HpackEncoder<std::uint32_t>{
            m_table.get(),
            std::span<const interfaces::io::HeaderEntry>(header_entries),
            m_max_frame_size,
            [&](std::span<const std::byte> data, codec::hpack::HpackFlushReason reason)
            {
                const auto TYPE =
                    first_frame ? types::FrameType::HEADERS : types::FrameType::CONTINUATION;
                // Only the last chunk gets END_HEADERS — the encoder signals that via `reason`.
                const std::uint8_t FLAGS =
                    (reason == codec::hpack::HpackFlushReason::END)
                        ? static_cast<std::uint8_t>(types::Flags::END_HEADERS)
                        : std::uint8_t{0};
                output.append_range(
                    std::views::empty<std::byte> | FrameHeaderClosureAdaptor{
                                                       static_cast<std::uint32_t>(data.size()),
                                                       TYPE,
                                                       FLAGS,
                                                       STREAM_ID
                                                   }
                );
                output.append_range(data);
                first_frame = false;
            }
        }();

        // Empty body still needs to close the stream — one empty DATA frame with END_STREAM
        // instead of skipping DATA altogether.
        if (m_res.get().get_body().empty()) {
            std::uint8_t data_flags = m_flags | types::Flags::END_STREAM;

            auto frame = FrameBuilder<types::FrameRole::SENDER>{}
                             .add_type(types::FrameType::DATA)
                             .add_flags(data_flags)
                             .add_stream_id(STREAM_ID)
                             .build();

            output.append_range(
                std::views::empty<std::byte> |
                WriteFrameBuilderAdaptor{std::move(frame), m_max_frame_size}
            );
        } else {
            // Real body — hand off to WriteFrameClosureAdapter for chunking + END_STREAM on
            // the last DATA frame.
            output.append_range(
                m_res.get().get_body() | WriteFrameClosureAdapter{
                                             STREAM_ID,
                                             types::FrameType::DATA,
                                             m_flags,
                                             m_max_frame_size
                                         }
            );
        }
    }

    std::reference_wrapper<HttpResponse> m_res;
    std::reference_wrapper<codec::hpack::HPackTable> m_table;
    std::size_t m_max_frame_size;
    std::uint8_t m_flags;
};

} // namespace io::layer::http2

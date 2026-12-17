module;
#include <cassert>
#include <ranges>
export module io_layer_http2:write_http_request_adaptor;

import std;
import io_types;
import hashmap;
import interfaces;
import io_base_compressions;
import io_buffering;
import utils_encode;
import interfaces;
import :frame;


export import :http_request;
export namespace io::layer::http2 {

class WriteHttpRequestAdaptor : public std::ranges::range_adaptor_closure<WriteHttpRequestAdaptor>
{
public:
    /**
     * @brief Stores the request, HPACK table, and frame-chunking config to encode with.
     * @warning All references; the caller must outlive this adaptor.
     * @param req the request to encode.
     * @param table the HPACK dynamic table to encode header field references against.
     * @param max_frame_size the slice size for header block and body payload chunks.
     * @param flags base flags applied to the DATA frame(s) when the body is non-empty.
     */
    explicit constexpr WriteHttpRequestAdaptor(
        HttpRequest& req,
        codec::hpack::HPackTable& table,
        std::size_t max_frame_size,
        std::uint8_t flags = 0
    ) :
        m_req{req},
        m_table{table},
        m_max_frame_size{max_frame_size},
        m_flags{flags}
    {
    }

    /**
     * @brief Encodes the request onto `output`: HPACK headers, then body frames.
     * @warning The callback runs repeatedly: use `output` as an lvalue or hit a use-after-move.
     * @note Declared `auto` but never returns — resolves to `void`; work happens in place.
     * @tparam R a viewable range this appends the encoded request bytes onto.
     * @param output the range to append the encoded request onto — mutated in place.
     */
    template<std::ranges::viewable_range R>
    // NOLINTNEXTLINE(cppcoreguidelines-missing-std-forward) — output is mutated via
    // append_range() across multiple flush-callback invocations; forwarding it would
    // use-after-move after the first call
    auto operator()(R&& output) const
    {
        const auto STREAM_ID = m_req.get().get_stream_id();
        auto header_entries = m_req.get().get_headers();

        // Tracks whether the encoder's flush callback has fired yet — first flush emits
        // HEADERS, every one after that emits CONTINUATION.
        bool first_frame = true;

        // HPACK-encode every header entry, letting the encoder decide where the chunk
        // boundaries fall — each chunk gets its own frame header written on flush.
        codec::hpack::HpackEncoder<std::uint32_t>{
            m_table.get(),
            std::span<const interfaces::io::HeaderEntry>(header_entries),
            m_max_frame_size,
            [&](std::span<const std::byte> data, codec::hpack::HpackFlushReason reason)
            {
                const auto TYPE =
                    first_frame ? types::FrameType::HEADERS : types::FrameType::CONTINUATION;
                // END_HEADERS only lands on the final chunk — the encoder tells us via
                // `reason`.
                const std::uint8_t FLAGS =
                    (reason == codec::hpack::HpackFlushReason::END)
                        ? static_cast<std::uint8_t>(types::Flags::END_HEADERS)
                        : std::uint8_t{0};
                // NOTE: this flush callback can fire multiple times (once per HPACK chunk), so
                // `output` — a forwarding reference captured above — must be used as an lvalue
                // here rather than forwarded; forwarding it on every call would make each call
                // after the first a use-after-move.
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

        // No body — still gotta close the stream, so emit a single empty DATA frame carrying
        // END_STREAM rather than skipping DATA entirely.
        if (m_req.get().get_body().empty()) {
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
            // Real body — let WriteFrameClosureAdapter handle the chunking and END_STREAM
            // placement on the last DATA frame.
            output.append_range(
                m_req.get().get_body() | WriteFrameClosureAdapter{
                                             STREAM_ID,
                                             types::FrameType::DATA,
                                             m_flags,
                                             m_max_frame_size
                                         }
            );
        }
    }

    std::reference_wrapper<HttpRequest> m_req;
    std::reference_wrapper<codec::hpack::HPackTable> m_table;
    std::size_t m_max_frame_size;
    std::uint8_t m_flags;
};

} // namespace io::layer::http2

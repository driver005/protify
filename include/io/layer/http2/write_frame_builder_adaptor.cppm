module;
#include <cstddef>
#include <iterator>
#include <print>
#include <ranges>
#include <utility>
export module io_layer_http2:write_frame_builder_adaptor;

import std;
import io_types;
import error;
import io_base_compressions;
import telemetry;
import shared;
import :consts;


export import :frame_builder;
export import :write_frame_closure_adapter;
export namespace io::layer::http2 {

class WriteFrameBuilderAdaptor : public std::ranges::range_adaptor_closure<WriteFrameBuilderAdaptor>
{
public:
    /**
     * @brief Takes ownership of a finished `FrameBuilder` plus its chunking config.
     * @param frame the finished builder to encode. Taken by value, moved in.
     * @param max_frame_size the slice size the builder's payload gets chunked to.
     * @param end_stream_after_data forwarded to `WriteFrameClosureAdapter`.
     * @param no_data forwarded to `WriteFrameClosureAdapter`.
     */
    explicit constexpr WriteFrameBuilderAdaptor(
        FrameBuilder<types::FrameRole::SENDER> frame,
        std::size_t max_frame_size,
        bool end_stream_after_data = false,
        bool no_data = false
    ) :
        m_frame{std::move(frame)},
        m_max_frame_size{max_frame_size},
        m_end_stream_after_data{end_stream_after_data},
        m_no_data{no_data}
    {
    }

    /**
     * @brief Concatenates `range` with the framed bytes of `m_frame`'s payload.
     * @tparam R a viewable range this appends the encoded frame bytes onto.
     * @param range the range to append the encoded frame onto.
     * @return `range` followed by the encoded frame bytes, lazily joined.
     */
    template<std::ranges::viewable_range R>
    auto operator()(R&& range) const
    {
        return std::views::concat(
            std::forward<R>(range),
            m_frame.get_payload() | WriteFrameClosureAdapter{
                                        m_frame.get_stream_id(),
                                        m_frame.get_type(),
                                        m_frame.get_flags(),
                                        m_max_frame_size,
                                        m_end_stream_after_data,
                                        m_no_data
                                    }
        );
    }

    /**
     * @brief No-arg overload: same as calling `operator()` on an empty byte range.
     * @return the encoded frame bytes, standalone.
     */
    auto operator()() const
    {
        return (*this)(std::views::empty<std::byte>);
    }

private:
    FrameBuilder<types::FrameRole::SENDER> m_frame;
    std::size_t m_max_frame_size;
    bool m_end_stream_after_data;
    bool m_no_data;
};

} // namespace io::layer::http2

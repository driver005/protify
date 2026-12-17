export module io_buffering:advance_reader_adaptor;

import std;
import :reader;

export namespace io::buffering {

class AdvanceReaderAdaptor : public std::ranges::range_adaptor_closure<AdvanceReaderAdaptor>
{
public:
    /**
     * @brief Binds a reader and a byte count to consume when invoked.
     * @param view reader to consume from.
     * @param count bytes to consume.
     */
    explicit constexpr AdvanceReaderAdaptor(BufferReader& view, std::size_t count) :
        m_view{view},
        m_count{count}
    {
    }

    /**
     * @brief Consumes `m_count` bytes, then passes `result` through untouched.
     * @tparam T type flowing through the pipe.
     * @param result value forwarded through unchanged.
     * @return `result`, forwarded; only the consume side effect matters.
     */
    template<typename T>
    T operator()(T&& result) const
    {
        m_view.get().consume(m_count);
        return std::forward<T>(result);
    }

    std::reference_wrapper<BufferReader> m_view;
    std::size_t m_count;
};


} // namespace io::buffering

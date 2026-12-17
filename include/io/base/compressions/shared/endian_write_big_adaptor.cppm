export module io_base_compressions:endian_write_big_adaptor;

import std;


import :endian_big_view;
export namespace io::shared_codec::endian {

template<std::unsigned_integral UInt = std::uint32_t>
class WriteBigEndianAdaptor : public std::ranges::range_adaptor_closure<WriteBigEndianAdaptor<UInt>>
{
public:
    /**
     * @brief Binds the value to serialize.
     * @param val integer to write when invoked.
     */
    explicit constexpr WriteBigEndianAdaptor(UInt val) :
        m_val{val}
    {
    }

    /**
     * @brief Yields `m_val` as a standalone big-endian view.
     * @return empty-base view.
     */
    constexpr auto operator()() const
    {
        return BigEndianView<std::ranges::empty_view<std::byte>, UInt>{m_val};
    }

    /**
     * @brief Appends `m_val`'s big-endian bytes to `range`.
     * @tparam R piped range type.
     * @param range range to extend.
     * @return `range` followed by the encoded bytes.
     */
    template<std::ranges::viewable_range R>
    constexpr auto operator()(R&& range) const
    {
        return std::views::concat(
            std::forward<R>(range),
            BigEndianView<std::views::all_t<R>, UInt>{m_val}
        );
    }

    UInt m_val;
};

} // namespace io::shared_codec::endian

export module io_base_compressions:endian_write_variant_adaptor;

import std;


import :endian_variant_view;
export namespace io::shared_codec::endian {

template<std::unsigned_integral UInt = std::uint32_t>
class WriteVariantEndianAdaptor :
    public std::ranges::range_adaptor_closure<WriteVariantEndianAdaptor<UInt>>
{
public:
    /**
     * @brief Binds the value to serialize.
     * @param val integer to write when invoked.
     */
    explicit constexpr WriteVariantEndianAdaptor(UInt val) :
        m_val{val}
    {
    }

    /**
     * @brief Yields `m_val` as a standalone variant-endian view.
     * @return empty-base view.
     */
    constexpr auto operator()() const
    {
        return VariantEndianView<std::ranges::empty_view<std::byte>, UInt>{m_val};
    }

    /**
     * @brief Appends `m_val`'s variable-length bytes to `range`.
     * @tparam R piped range type.
     * @param range range to extend.
     * @return `range` followed by the encoded bytes.
     */
    template<std::ranges::viewable_range R>
    constexpr auto operator()(R&& range) const
    {
        return std::views::concat(
            std::forward<R>(range),
            VariantEndianView<std::views::all_t<R>, UInt>{m_val}
        );
    }

    UInt m_val;
};

} // namespace io::shared_codec::endian

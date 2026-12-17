export module io_base_compressions:endian_read_variant_adaptor;

import std;


import :endian_read_big_adaptor;
export namespace io::shared_codec::endian {

template<std::unsigned_integral UInt = std::uint32_t>
class ReadVariantEndianAdaptor :
    public std::ranges::range_adaptor_closure<ReadVariantEndianAdaptor<UInt>>
{
public:
    /** @brief Default ctor; no value bound. */
    explicit constexpr ReadVariantEndianAdaptor() = default;

    /**
     * @brief Decodes a prefix-tagged big-endian integer from `data`.
     * @warning Assumes `data` holds the full length; truncated input reads past the end.
     * @tparam R viewable byte range.
     * @param data bytes to decode, prefix byte first.
     * @return decoded integer.
     */
    template<std::ranges::viewable_range R>
    UInt operator()(R&& data) const
    {
        // Peel off byte 0 first — its top 2 bits say how many bytes the whole value spans (1, 2,
        // 4, or 8, via the `1 << prefix` trick).
        std::uint8_t first = data | std::views::take(1) | ReadBigEndianAdaptor<std::uint8_t>{};
        std::uint8_t prefix = (first >> 6) & 0x03;
        std::size_t length = 1UZ << prefix;

        // Fold the remaining `length - 1` bytes in on top of byte 0's low 6 bits (the actual
        // value bits, prefix stripped off).
        return std::ranges::fold_left(
            std::forward<R>(data) | std::views::drop(1) | std::views::take(length - 1),
            static_cast<UInt>(first & 0x3F),
            [](UInt acc, auto byte_value)
            {
                return static_cast<UInt>((acc << 8) | std::to_integer<std::uint8_t>(byte_value));
            }
        );
    }
};

} // namespace io::shared_codec::endian

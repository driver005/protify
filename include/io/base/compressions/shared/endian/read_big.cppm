export module io_base_compressions:endian_read_big_adaptor;

import std;


export namespace io::shared_codec::endian {

template<std::unsigned_integral UInt = std::uint32_t>
class ReadBigEndianAdaptor : public std::ranges::range_adaptor_closure<ReadBigEndianAdaptor<UInt>>
{
public:
    /** @brief Default ctor; the value comes from the piped range. */
    explicit constexpr ReadBigEndianAdaptor() = default;

    /**
     * @brief Folds `data` into a `UInt`, most significant byte first.
     * @tparam R viewable byte range.
     * @param data bytes to decode.
     * @throws std::runtime_error if `data` exceeds `sizeof(UInt)` bytes.
     * @return decoded value, or 0 for empty input.
     */
    template<std::ranges::viewable_range R>
    UInt operator()(R&& data) const
    {
        std::size_t dist = std::ranges::distance(data);

        // Hard L if the caller hands over more bytes than `UInt` can hold — no silent truncation.
        if (dist > sizeof(UInt)) {
            throw std::runtime_error(
                std::format("Too many bytes ({}) to fit into {}-byte integer", dist, sizeof(UInt))
            );
        }

        // Nothing to fold, bail with zero.
        if (dist == 0) {
            return UInt{0};
        }

        // Fold left, most-significant byte first: shift what's accumulated so far up by a byte
        // and OR the next one in.
        return std::ranges::fold_left(
            std::forward<R>(data),
            UInt{0},
            [](UInt acc, std::byte byte_value)
            {
                return static_cast<UInt>((acc << 8) | std::to_integer<std::uint8_t>(byte_value));
            }
        );
    }
};

} // namespace io::shared_codec::endian

export module io_base_compressions:huffman_adaptors;
import std;
import error;
import :shared_types;


import :huffman_encode_view;
import :huffman_decode_view;
export namespace io::shared_codec::huffman {

class HuffmanEncodeAdaptor : public std::ranges::range_adaptor_closure<HuffmanEncodeAdaptor>
{
public:
    /**
     * @brief Wraps `range` in a lazy Huffman encode view.
     * @tparam R viewable range type.
     * @param range char/byte range to encode.
     * @return view over `range`.
     */
    template<std::ranges::viewable_range R>
        requires std::convertible_to<std::ranges::range_value_t<R>, std::byte>
    [[nodiscard]] auto operator()(R&& range) const
    {
        return HuffmanEncodeView<std::views::all_t<R>>{std::views::all(std::forward<R>(range))};
    }
};

template<int W = 4>
    requires DecodeWidth<W>
class HuffmanDecodeAdaptor : public std::ranges::range_adaptor_closure<HuffmanDecodeAdaptor<W>>
{
public:
    /**
     * @brief Wraps `range` in a lazy Huffman decode view.
     * @tparam R viewable range type.
     * @param range byte range to decode.
     * @return view over `range`.
     */
    template<std::ranges::viewable_range R>
        requires std::same_as<std::ranges::range_value_t<R>, std::byte>
    [[nodiscard]] auto operator()(R&& range) const
    {
        return HuffmanDecodeView<W, std::views::all_t<R>>{std::views::all(std::forward<R>(range))};
    }
};

template<int W = 4>
    requires DecodeWidth<W>
class Huffman
{
public:
    /**
     * @brief Returns a pipeable encode adaptor.
     * @return a stateless adaptor.
     */
    [[nodiscard]] HuffmanEncodeAdaptor encode() const noexcept
    {
        return {};
    }

    /**
     * @brief Returns a pipeable decode adaptor at width `W`.
     * @return a stateless adaptor.
     */
    [[nodiscard]] HuffmanDecodeAdaptor<W> decode() const noexcept
    {
        return {};
    }
};

} // namespace io::shared_codec::huffman

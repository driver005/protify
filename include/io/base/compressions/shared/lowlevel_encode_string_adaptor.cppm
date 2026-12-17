module;
#include <cstddef>
#include <cstdint>
#include <utility>
export module io_base_compressions:lowlevel_encode_string_adaptor;

import std;
import error;
import :shared_endian;
import :shared_types;
import :shared_huffman;


import :lowlevel_encode_int_adaptor;
export namespace io::shared_codec::lowlevel {

template<int Width>
class EncodeStringAdaptor : public std::ranges::range_adaptor_closure<EncodeStringAdaptor<Width>>
{
public:
    /**
     * @brief Stashes the string encoding parameters.
     * @param huffman_encode requested Huffman mode; currently ignored.
     * @param prefix_size length-prefix width in bits, 7 by default.
     */
    explicit constexpr EncodeStringAdaptor(
        bool huffman_encode,
        std::uint8_t prefix_size = 7U
    ) noexcept :
        m_huffman{huffman_encode},
        m_prefix_size{prefix_size}
    {
    }

    /**
     * @brief Encodes `data` as a length-prefixed, always-raw byte view.
     * @warning The Huffman branch is disabled, so `huffman_encode` has no effect yet.
     * @tparam R forward range type piped in.
     * @param data bytes to encode.
     * @return length prefix followed by the raw bytes.
     */
    template<std::ranges::forward_range R>
        requires std::convertible_to<std::ranges::range_value_t<R>, std::byte>
    [[nodiscard]] auto operator()(R&& data) const
    {
        // Huffman path's disabled for now — see the @warning above, m_huffman is stored but
        // never actually branched on here.
        // if (m_huffman) {
        //     auto encoded = std::forward<R>(data) | huffman::HuffmanEncodeAdaptor{};
        //
        //     const auto LEN = static_cast<std::uint32_t>(std::ranges::distance(encoded));
        //
        //     return std::views::concat(
        //         LEN | EncodeIntAdaptor<std::uint32_t>{m_prefix_size,
        //         PrefixHelper::HUFFMAN_ENABLED}, encoded);
        // }

        // Raw-only path: measure the range, then concat the length-prefix encoding with the
        // range's own bytes.
        const auto LEN = static_cast<std::uint32_t>(std::ranges::distance(data));

        return std::views::concat(
            LEN | EncodeIntAdaptor<std::uint32_t>{m_prefix_size, PrefixHelper::HUFFMAN_DISABLED},
            std::forward<R>(data)
        );
    }

private:
    bool m_huffman;
    std::uint8_t m_prefix_size;
};

} // namespace io::shared_codec::lowlevel

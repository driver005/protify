module;
#include <cstddef>
#include <cstdint>
#include <utility>
export module io_base_compressions:lowlevel_decode_string_adaptor;

import std;
import error;
import :shared_endian;
import :shared_types;
import :shared_huffman;


import :lowlevel_decode_int_adaptor;
import :lowlevel_encode_int_adaptor;
export namespace io::shared_codec::lowlevel {

template<int Width>
class DecodeStringAdaptor : public std::ranges::range_adaptor_closure<DecodeStringAdaptor<Width>>
{
public:
    /** @brief Stateless adaptor; `Width` sets the Huffman decode width. */
    explicit constexpr DecodeStringAdaptor() noexcept = default;

    /**
     * @brief Decodes a length-prefixed string, Huffman when the H-bit is set.
     * @warning `data` is forwarded then read again; pass a view, never a temporary owner.
     * @tparam R viewable byte range type.
     * @param data encoded string bytes.
     * @return decoded string and consumed byte count.
     * @throws error::http::TruncatedDataError if `data` is empty.
     * @throws error::http::StringDecodeError if the length or body is out of bounds.
     */
    template<std::ranges::viewable_range R>
        requires std::same_as<std::ranges::range_value_t<R>, std::byte>
    [[nodiscard]] std::pair<std::string, std::size_t> operator()(R&& data) const
    {
        auto all = std::views::all(std::forward<R>(data));
        const auto TOTAL = static_cast<std::size_t>(std::ranges::distance(all));

        if (TOTAL == 0) {
            throw error::http::TruncatedDataError{};
        }

        // Peek the H-bit off the first byte to decide raw vs. Huffman decode further down.
        const bool H_FLAG = (data | std::views::take(1) |
                             io::shared_codec::endian::ReadBigEndianAdaptor<std::uint8_t>{}) &
                            0x80U;

        // Decode the 7-bit-prefixed length, then validate it against both the sanity cap and
        // what's actually left in the range before trusting it for slicing.
        const auto LENGTH = all | DecodeIntAdaptor<std::uint32_t>{7U};
        const auto HEADER = LENGTH.consumed();

        if (LENGTH.value() > MAX_LENGTH) {
            throw error::http::StringDecodeError{"exceeds kMaxLength"};
        }
        if (HEADER + LENGTH.value() > TOTAL) {
            throw error::http::StringDecodeError{"truncated string data"};
        }

        // Slice out just the body bytes, past the length header.
        auto body = all | std::views::drop(HEADER) | std::views::take(LENGTH.value());

        const std::size_t CONSUMED = HEADER + LENGTH.value();

        // H-bit set means the body's Huffman-compressed — decode it through the adaptor.
        if (H_FLAG) {
            return {
                body | huffman::HuffmanDecodeAdaptor<Width>{} | std::ranges::to<std::string>(),
                CONSUMED
            };
        }

        // Otherwise it's plain bytes — just reinterpret each std::byte as a char.
        return {
            body |
                std::views::transform(
                    [](std::byte byte) noexcept
                    {
                        return static_cast<char>(std::to_integer<std::uint8_t>(byte));
                    }
                ) |
                std::ranges::to<std::string>(),
            CONSUMED
        };
    }

private:
    static constexpr std::size_t MAX_LENGTH = 65'536;
};

} // namespace io::shared_codec::lowlevel

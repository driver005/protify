module;
#include <cstddef>
#include <cstdint>
#include <utility>
export module io_base_compressions:lowlevel_decode_int_adaptor;

import std;
import error;
import :shared_endian;
import :shared_types;
import :shared_huffman;


export namespace io::shared_codec::lowlevel {

template<std::unsigned_integral UInt = std::uint32_t, std::size_t PrefixOffset = 0>
class DecodeIntAdaptor :
    public std::ranges::range_adaptor_closure<DecodeIntAdaptor<UInt, PrefixOffset>>
{
public:
    /**
     * @brief Stashes the prefix size for reuse.
     * @param prefix_size prefix width in bits.
     */
    explicit constexpr DecodeIntAdaptor(std::uint8_t prefix_size) noexcept :
        m_prefix_size{prefix_size}
    {
    }

    /**
     * @brief Decodes a prefix-int straight from a piped byte range.
     * @tparam R viewable byte range type.
     * @param data encoded bytes; only what the encoding needs is consumed.
     * @return decoded value, prefix metadata, and consumed byte count.
     * @throws std::invalid_argument if `m_prefix_size` is outside [1, 8].
     * @throws error::http::TruncatedDataError if `data` is empty.
     * @throws error::http::IntegerDecodeError on overflow or a missing terminal byte.
     */
    template<std::ranges::viewable_range R>
        requires std::same_as<std::ranges::range_value_t<R>, std::byte>
    [[nodiscard]] DecodeIntResult<UInt> operator()(R&& data) const
    {
        // Guard the prefix width up front — everything below assumes it's a sane bit count.
        if (m_prefix_size < 1 || 8 < m_prefix_size) {
            throw std::invalid_argument{"prefix must be in range [1,8] (inclusive)"};
        }

        auto all = std::forward<R>(data);
        // const auto TOTAL = static_cast<std::size_t>(std::ranges::distance(all));

        if (std::ranges::empty(all)) {
            throw error::http::TruncatedDataError{};
        }

        // Pull the first byte and mask out the prefix metadata bits (if the caller wants them).
        const auto FIRST_BYTE = all | std::views::take(1) |
                                io::shared_codec::endian::ReadBigEndianAdaptor<std::uint8_t>{};

        std::size_t consumed = 1;

        std::uint8_t prefix_metadata = 0;

        if constexpr (PrefixOffset > 0) {
            prefix_metadata = static_cast<std::uint8_t>(FIRST_BYTE >> m_prefix_size);
        }

        const UInt MASK = static_cast<UInt>((1U << m_prefix_size) - 1U);
        UInt value = static_cast<UInt>(FIRST_BYTE & MASK);

        // Value fits entirely in the prefix — short-circuit, no continuation bytes to read.
        if (value < MASK) {
            return {value, prefix_metadata, consumed};
        }

        // Otherwise walk continuation bytes one at a time via find_if, folding each one's low 7
        // bits into `value` until a terminal byte (MSB clear) shows up.
        auto sub_range = all | std::views::drop(consumed);

        auto terminal_it = std::ranges::find_if(
            sub_range,
            [&](auto byte)
            {
                const std::size_t SHIFT = (consumed - 1) * 7U;

                // Guard against bit-shift overflow (e.g., shifting by 32+ on a uint32_t)
                if (SHIFT >= std::numeric_limits<UInt>::digits) {
                    throw error::http::IntegerDecodeError{
                        "overflow: integer exceeds type capacity"
                    };
                }

                const UInt SHIFTED = (std::to_integer<UInt>(byte) & 0x7FU) << SHIFT;

                // Check for overflow before adding the shifted value to the total value.
                // Clang and GCC only sorry!
                if (__builtin_add_overflow(value, SHIFTED, &value)) {
                    throw error::http::IntegerDecodeError{"overflow: accumulation wrapped around"};
                }

                ++consumed;

                // Terminate the iteration instantly when the MSB is 0 (terminal byte)
                return (std::to_integer<std::uint8_t>(byte) & 0x80U) == 0;
            }
        );

        // If we exhaust the range but no terminal byte is found, the stream is cut off.
        if (terminal_it == std::ranges::end(sub_range)) {
            throw error::http::IntegerDecodeError{"truncated continuation: missing final byte"};
        }

        return {value, prefix_metadata, consumed};
    }

private:
    std::uint8_t m_prefix_size;
};

} // namespace io::shared_codec::lowlevel

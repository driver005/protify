module;
#include <cstddef>
#include <cstdint>
#include <utility>
export module io_base_compressions:shared_lowlevel;

import std;
import error;
import :shared_endian;
import :shared_types;
import :shared_huffman;

export namespace io::shared_codec::lowlevel {

template<std::unsigned_integral UInt = std::uint32_t>
class EncodeIntView : public std::ranges::view_interface<EncodeIntView<UInt>>
{
public:
    class Iterator
    {
    public:
        using iterator_category = std::forward_iterator_tag;
        using iterator_concept = std::forward_iterator_tag;
        using value_type = std::byte;
        using reference = std::byte;
        using difference_type = std::ptrdiff_t;

        /** @brief Default ctor for sentinel/empty iterators only. */
        Iterator() = default;

        /**
         * @brief Points at octet `pos` of the lazily computed prefix-int encoding.
         * @param data integer value being encoded.
         * @param prefix_size prefix width in bits.
         * @param prefix fixed high bits OR'd into the first octet.
         * @param pos octet this iterator points at; 0 is begin().
         */
        Iterator(UInt data, std::uint8_t prefix_size, std::uint8_t prefix, std::size_t pos = 0) :
            m_data{data},
            m_max_prefix{static_cast<UInt>((1U << prefix_size) - 1U)},
            m_prefix{prefix},
            m_pos{pos}
        {
        }

        /**
         * @brief Computes the octet at the current position.
         * @return byte at `m_pos`.
         */
        reference operator*() const noexcept
        {
            const auto MASK = static_cast<std::uint8_t>(m_max_prefix);
            // First octet is special — either the value fits inline alongside the prefix bits,
            // or (if not) the octet is just the prefix maxed out, with the value's overflow
            // spilling into continuation octets.
            if (m_pos == 0) {
                if (m_data < m_max_prefix) {
                    return static_cast<std::byte>(
                        (m_prefix & ~MASK) | static_cast<std::uint8_t>(m_data)
                    );
                }
                return static_cast<std::byte>(m_prefix | MASK);
            }

            // Continuation octet — shift out the 7-bit chunk for this position and set the
            // high bit if there's more to come after it.
            UInt remainder = static_cast<UInt>(m_data - m_max_prefix) >> (7U * (m_pos - 1U));

            const bool MORE = (remainder >> 7U) > 0U;
            return MORE ? static_cast<std::byte>((remainder & 0x7FU) | 0x80U)
                        : static_cast<std::byte>(remainder & 0x7FU);
        }

        /**
         * @brief Steps to the next octet.
         * @return `*this`.
         */
        Iterator& operator++() noexcept
        {
            ++m_pos;
            return *this;
        }

        /**
         * @brief Postfix step.
         * @return the pre-step copy.
         */
        Iterator operator++(int) noexcept
        {
            auto old = *this;
            ++*this;
            return old;
        }

        /**
         * @brief Compares positions; encoding parameters are shared.
         * @param other iterator to compare against.
         * @return true on the same octet index.
         */
        bool operator==(const Iterator& other) const noexcept
        {
            return m_pos == other.m_pos;
        }

    private:
        UInt m_data;
        UInt m_max_prefix;
        std::uint8_t m_prefix{};
        std::size_t m_pos{};
    };

    /**
     * @brief Lazily views the prefix-int encoding of `data`.
     * @tparam PrefixType prefix tag type, castable to `std::uint8_t`.
     * @param data integer to encode.
     * @param prefix_size prefix width in bits, 1 through 8.
     * @param prefix_data fixed high bits OR'd into the first octet.
     * @throws std::invalid_argument if `prefix_size` is outside [1, 8].
     */
    template<typename PrefixType>
        requires CastableToUint8<PrefixType>
    explicit EncodeIntView(UInt data, std::uint8_t prefix_size, PrefixType prefix_data) :
        m_data{data},
        m_prefix_size{prefix_size},
        m_prefix{
            std::is_same_v<PrefixType, std::uint8_t> ? prefix_data
                                                     : static_cast<std::uint8_t>(prefix_data)
        },
        m_size{compute_size(data, prefix_size)}
    {
        if (prefix_size < 1 || 8 < prefix_size) {
            throw std::invalid_argument{"prefix must be in range [1,8] (inclusive)"};
        }
    }

    /**
     * @brief Iterator at the prefix octet.
     * @return iterator at octet 0.
     */
    [[nodiscard]] Iterator begin() const noexcept
    {
        return {m_data, m_prefix_size, m_prefix, 0};
    }

    /**
     * @brief Iterator one past the last octet.
     * @return iterator at `m_size`.
     */
    [[nodiscard]] Iterator end() const noexcept
    {
        return {m_data, m_prefix_size, m_prefix, m_size};
    }

    /**
     * @brief Reports the total encoded length.
     * @return octet count.
     */
    [[nodiscard]] std::size_t size() const noexcept
    {
        return m_size;
    }

private:
    UInt m_data;
    std::uint8_t m_prefix_size;
    std::uint8_t m_prefix;
    std::size_t m_size;

    /**
     * @brief Counts the octets `data` needs without encoding it.
     * @param data value being sized up.
     * @param prefix_size prefix width in bits.
     * @return total octet count, prefix plus continuations.
     */
    static constexpr std::size_t compute_size(UInt data, std::uint8_t prefix_size) noexcept
    {
        const UInt MAX_PREFIX = static_cast<UInt>((1U << prefix_size) - 1U);
        // Fits entirely in the prefix octet — one byte, done.
        if (data < MAX_PREFIX) {
            return 1;
        }
        // Otherwise the prefix octet is fixed (counts as 1), and every remaining 7-bit group of
        // the overflow needs its own continuation octet.
        data -= MAX_PREFIX;
        std::size_t comp_size = 2;
        while (data > 0x7FU) {
            data >>= 7;
            ++comp_size;
        }
        return comp_size;
    }
};

// The integer is less than 2^N - 1 (N = 5):
//   0   1   2   3   4   5   6   7
// +---+---+---+---+---+---+---+---+
// | ? | ? | ? |       Value       |
// +---+---+---+-------------------+
//
// Or the integer is greater(grammer is a bitch) than 2^N - 1 (N = 5):
//
//   0   1   2   3   4   5   6   7
// +---+---+---+---+---+---+---+---+
// | ? | ? | ? | 1   1   1   1   1 |
// +---+---+---+-------------------+
// | 1 |    Value-(2^N-1) LSB      |
// +---+---------------------------+
//                ...
// +---+---------------------------+
// | 0 |    Value-(2^N-1) MSB      |
// +---+---------------------------+
template<std::unsigned_integral UInt = std::uint32_t>
class EncodeIntAdaptor : public std::ranges::range_adaptor_closure<EncodeIntAdaptor<UInt>>
{
public:
    /**
     * @brief Stashes the prefix parameters for reuse.
     * @tparam PrefixType prefix tag type, castable to `std::uint8_t`.
     * @param prefix_size prefix width in bits.
     * @param prefix_data fixed high bits OR'd into the first octet.
     */
    template<typename PrefixType>
        requires CastableToUint8<PrefixType>
    explicit constexpr EncodeIntAdaptor(std::uint8_t prefix_size, PrefixType prefix_data) noexcept :
        m_prefix_size{prefix_size},
        m_prefix{static_cast<std::uint8_t>(prefix_data)}
    {
    }

    /**
     * @brief Turns `data` into a lazy encoded view.
     * @param data value to encode.
     * @return view using this adaptor's stashed prefix parameters.
     */
    [[nodiscard]] EncodeIntView<UInt> operator()(UInt data) const
    {
        return EncodeIntView<UInt>{data, m_prefix_size, m_prefix};
    }

private:
    std::uint8_t m_prefix_size;
    std::uint8_t m_prefix;
};

// decode I from the next N bits
//  if I < 2^N - 1, return I
//  else
//      M = 0
//      repeat
//          B = next octet
//          I = I + (B & 127) * 2^M
//          M = M + 7
//      while B & 128 == 128
//      return I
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

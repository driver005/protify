module;
#include <cstddef>
#include <cstdint>
#include <utility>
export module io_base_compressions:lowlevel_encode_int_view;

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

} // namespace io::shared_codec::lowlevel

export module io_base_compressions:huffman_encode_view;
import std;
import error;
import :shared_types;


import :huffman_consts;
export namespace io::shared_codec::huffman {

// HuffmanEncodeView
//
// Lazy std::byte-producing range over an input char/byte sequence.
//
// Algorithm: 64-bit MSB-first accumulator.
template<std::ranges::input_range R>
    requires std::convertible_to<std::ranges::range_value_t<R>, std::byte>
class HuffmanEncodeView
{
public:
    class Iterator
    {
    public:
        using value_type = std::byte;
        using reference = std::byte;
        using difference_type = std::ptrdiff_t;
        using iterator_category = std::input_iterator_tag;
        using iterator_concept = std::input_iterator_tag;

        /** @brief Default ctor for sentinel/empty iterators only. */
        Iterator() = default;

        /**
         * @brief Attaches to `base` and primes the bit accumulator.
         * @param base input range; only begin/end are held, not a copy.
         */
        explicit Iterator(R& base) :
            m_inner{std::ranges::begin(base)},
            m_end{std::ranges::end(base)}
        {
            advance();
        }

        /**
         * @brief Returns the next buffered output byte.
         * @return one encoded byte.
         */
        [[nodiscard]] std::byte operator*() const noexcept
        {
            return std::byte{static_cast<unsigned char>(m_bits >> (m_shift - 8))};
        }

        /**
         * @brief Drops the emitted byte and pulls in more bits.
         * @return `*this`.
         */
        Iterator& operator++()
        {
            m_shift -= 8;
            advance();
            return *this;
        }

        /** @brief Postfix step; the discarded copy is nobody's loss. */
        void operator++(int)
        {
            ++*this;
        }

        /**
         * @brief Sentinel check for range-for.
         * @return true once all input is padded out.
         */
        [[nodiscard]] bool operator==(std::default_sentinel_t /*unused*/) const noexcept
        {
            return m_done;
        }

    private:
        /**
         * @brief Pumps Huffman bits into the 64-bit accumulator.
         * @note Sets `m_done` when input is drained and the accumulator empties.
         */
        void advance()
        {
            // Keep pumping until at least one full output byte is buffered. A single symbol's
            // code is often shorter than 8 bits, so one pull isn't enough — the reader below
            // assumes m_shift >= 8.
            while (m_shift < 8) {
                // Input's exhausted — either we're fully drained (done), or there's a partial
                // byte left that needs EOS padding bits to round it out.
                if (m_inner == m_end) {
                    if (m_shift == 0) {
                        m_done = true;
                        return;
                    }
                    const int PAD = 8 - m_shift;
                    m_bits = (m_bits << PAD) | ((1ULL << PAD) - 1ULL);
                    m_shift = 8;
                } else {
                    // Normal motion — pull the next symbol's Huffman code and stack it onto the
                    // accumulator.
                    const auto [code, len] = CODES[std::to_integer<unsigned char>(*m_inner++)];
                    m_bits = (m_bits << len) | static_cast<std::uint64_t>(code);
                    m_shift += static_cast<int>(len);
                }
            }
        }

        std::ranges::iterator_t<R> m_inner;
        std::ranges::sentinel_t<R> m_end;
        std::uint64_t m_bits{};
        int m_shift{};
        bool m_done{};
    };

    /** @brief Empty view with no backing range; defaulted only. */
    HuffmanEncodeView() = default;

    /**
     * @brief Wraps `base` for lazy Huffman encoding.
     * @param base range to encode.
     */
    explicit HuffmanEncodeView(R base) :
        m_base{std::move(base)}
    {
    }

    /** @brief Trivial destructor; `m_base` owns its storage. */
    ~HuffmanEncodeView() = default;

    /** @brief Deleted; copying the base range may be arbitrarily expensive. */
    HuffmanEncodeView(const HuffmanEncodeView&) = delete;
    /** @brief Deleted for the same reason as the copy ctor. */
    HuffmanEncodeView& operator=(const HuffmanEncodeView&) = delete;
    /** @brief Defaulted; moving relocates `m_base`. */
    HuffmanEncodeView(HuffmanEncodeView&&) = default;
    /** @brief Defaulted move-assign; same as the move ctor. */
    HuffmanEncodeView& operator=(HuffmanEncodeView&&) = default;

    /**
     * @brief Starts the lazy encode.
     * @return iterator primed on `m_base`.
     */
    [[nodiscard]] Iterator begin()
    {
        return Iterator{m_base};
    }

    /**
     * @brief Marks the end of encoding.
     * @return a default sentinel.
     */
    [[nodiscard]] std::default_sentinel_t end() const noexcept
    {
        return {};
    }

private:
    R m_base;
};

template<std::ranges::input_range R>
HuffmanEncodeView(R&&) -> HuffmanEncodeView<std::views::all_t<R>>;

} // namespace io::shared_codec::huffman

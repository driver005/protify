export module io_base_compressions:byte_codec;

import std;
import shared;

export namespace io::shared_codec {

template<std::unsigned_integral UInt = std::uint32_t>
class ByteCodec
{
private:
    static constexpr std::uint64_t LIMIT_6BIT = 64;             // 2^6
    static constexpr std::uint64_t LIMIT_14BIT = 16'384;        // 2^14
    static constexpr std::uint64_t LIMIT_30BIT = 1'073'741'824; // 2^30

public:
    // --- Standard Fixed-Length Big-Endian ---

    /**
     * @brief Writes `val` as fixed-width big-endian bytes into `range`.
     * @tparam R writable byte range satisfying `shared::ByteRangeWriter`.
     * @param range destination, needs room for `sizeof(UInt)` bytes.
     * @param val value to encode.
     */
    template<shared::ByteRangeWriter R>
    static void write_big_endian(R&& range, UInt val)
    {
        constexpr std::size_t BYTES = sizeof(UInt);
        std::size_t index = 0UZ;

        std::ranges::generate(
            std::views::take(std::forward<R>(range), BYTES),
            [&index, val]()
            {
                const auto SHIFT = 8UZ * (BYTES - 1UZ - index++);
                return static_cast<std::byte>(val >> SHIFT);
            }
        );
    }

    /**
     * @brief Iterator flavour of the big-endian write; `out` advances past the bytes.
     * @tparam Out writable byte iterator satisfying `shared::ByteIteratorWriter`.
     * @param out iterator advanced in place past the encoded bytes.
     * @param val value to encode.
     */
    template<shared::ByteIteratorWriter Out>
    static void write_big_endian(Out& out, UInt val)
    {
        constexpr std::size_t BYTES = sizeof(UInt);
        // Delegate the actual byte-packing to the range overload, aimed at a counted view of
        // `out`.
        write_big_endian(std::views::counted(out, BYTES), val);
        // Walk `out` forward past what just got written, ready for whatever's next.
        std::advance(out, BYTES);
    }

    /**
     * @brief Decodes a big-endian `UInt` from `data`.
     * @tparam R readable byte range satisfying `shared::ByteRangeReader`.
     * @param data source bytes; short input is fine, oversized input is not.
     * @return decoded value.
     * @throws std::runtime_error if `data` holds more than `sizeof(UInt)` bytes.
     */
    template<shared::ByteRangeReader R>
    static UInt read_big_endian(R&& data)
    {
        constexpr std::size_t BYTES = sizeof(UInt);
        // Guard clause — more bytes than UInt can hold means the caller messed up, bail loud.
        if (std::ranges::size(data) > BYTES) {
            throw std::runtime_error("Too many bytes for uint64_t");
        }

        // Shift-and-OR each byte in, most significant first — that's big-endian, straight up.
        UInt val = 0;
        for (const auto BYTE: std::forward<R>(data)) {
            val = (val << 8) | std::to_integer<std::uint8_t>(BYTE);
        }

        return val;
    }

    /**
     * @brief Iterator flavour of the big-endian read.
     * @tparam It readable byte iterator satisfying `shared::ByteIteratorReader`.
     * @param itr iterator to read from.
     * @return decoded value.
     */
    template<shared::ByteIteratorReader It>
    UInt read_big_endian(It& itr)
    {
        constexpr std::size_t BYTES = sizeof(UInt);
        return static_cast<UInt>(read_big_endian(itr, BYTES));
    }

    // --- QUIC Variable-Length Integer encodeing/decodeing ---

    /**
     * @brief Writes `val` in QUIC varint form, using the smallest bucket that fits.
     * @tparam R writable byte range satisfying `shared::ByteRangeWriter`.
     * @param range destination with room for the chosen 1/2/4/8-byte bucket.
     * @param val value to encode.
     */
    template<shared::ByteRangeWriter R>
    static void write_varint(R&& range, UInt val)
    {
        // Pick the tightest 1/2/4/8-byte bucket for val.
        auto [prefix, length] = varint_encoding(val);
        // Hand off the actual byte-packing to the helper.
        write_varint_helper(std::forward<R>(range), val, prefix, length);
    }

    /**
     * @brief Iterator flavour of the QUIC varint write; `out` advances past it.
     * @tparam Out writable byte iterator satisfying `shared::ByteIteratorWriter`.
     * @param out iterator advanced in place by the encoded length.
     * @param val value to encode.
     */
    template<shared::ByteIteratorWriter Out>
    static void write_varint(Out& out, UInt val)
    {
        // Same bucket math as the range overload.
        auto [prefix, length] = varint_encoding(val);
        // Pack the value into a counted view of `out`.
        write_varint(std::views::counted(out, length), val, prefix, length);
        // Then walk `out` forward past however many bytes that bucket took.
        std::advance(out, length);
    }

    /**
     * @brief Decodes a QUIC varint from the front of `data`.
     * @tparam R readable byte range satisfying `shared::ByteRangeReader`.
     * @param data source bytes; only the leading bucket bytes are touched.
     * @return decoded value and its encoded length; `{0, 0}` on empty input.
     */
    template<shared::ByteRangeReader R>
    static std::pair<UInt, std::uint8_t> read_varint(R&& data)
    {
        // Guard clause — empty input means bet, nothing to decode.
        if (std::ranges::empty(data)) {
            return {0, 0};
        }

        // View data as plain uint8_t so the bit ops below don't need std::to_integer
        // everywhere.
        auto view = std::forward<R>(data) | std::views::transform(
                                                [](std::byte byte)
                                                {
                                                    return std::to_integer<std::uint8_t>(byte);
                                                }
                                            );

        // First byte's top 2 bits pick the length bucket; the low 6 bits are value's first
        // chunk.
        std::uint8_t first_byte = *std::ranges::begin(view);
        std::uint8_t prefix = first_byte >> 6;
        std::uint8_t length = 1 << prefix;
        UInt value = first_byte & 0x3F;

        // Fold in the rest of the bucket's bytes, most significant first.
        for (auto byte: view | std::views::drop(1) | std::views::take(length - 1)) {
            value = (value << 8) | byte;
        }

        return {value, length};
    }

    /**
     * @brief Reads a QUIC varint from `count` bytes starting at `itr`.
     * @tparam It readable byte iterator satisfying `shared::ByteIteratorReader`.
     * @param itr starting iterator, taken by value.
     * @param count bytes available to read.
     * @return decoded value and its encoded length.
     */
    template<shared::ByteIteratorReader It>
    static std::pair<UInt, std::uint8_t> read_varint(It itr, std::size_t count)
    {
        // Decode via the range overload over a counted view.
        auto result = read_varint(std::views::counted(itr, count));
        // Then walk the (by-value) iterator forward past what got consumed.
        std::advance(itr, result.second);
        return result;
    }

private:
    /**
     * @brief Picks the tightest QUIC varint bucket for `val`.
     * @param val value to size up.
     * @return the `{prefix, length}` pair for that bucket.
     */
    static constexpr std::pair<std::uint8_t, std::size_t> varint_encoding(UInt val)
    {
        // Smallest bucket that fits wins — 1/2/4/8 bytes, QUIC's four tiers.
        if (val < LIMIT_6BIT) {
            return {0x00, 1};
        }
        if (val < LIMIT_14BIT) {
            return {0x01, 2};
        }
        if (val < LIMIT_30BIT) {
            return {0x02, 4};
        }
        return {0x03, 8};
    }

    /**
     * @brief Packs `val` into `range` using a pre-selected QUIC bucket.
     * @tparam R writable byte range satisfying `shared::ByteRangeWriter`.
     * @param range destination with room for `length` bytes.
     * @param val value to encode.
     * @param prefix two-bit QUIC length prefix.
     * @param length bucket width in bytes.
     */
    template<shared::ByteRangeWriter R>
    static void write_varint_helper(R&& range, UInt val, std::uint8_t prefix, std::size_t length)
    {
        // Write first byte with 2-bit prefix and the first chunk of data
        // (6 bits, 14 bits, 30 bits, or 62 bits usable)
        *std::ranges::begin(range) =
            static_cast<std::byte>((val >> (8 * (length - 1))) | (prefix << 6));

        // Then the rest of the bucket, one byte at a time, most significant first.
        for (auto [i, b]: std::forward<R>(range) | std::views::drop(1) |
                              std::views::take(length - 1) | std::views::enumerate) {
            b = static_cast<std::byte>(val >> (8 * (length - 2 - i)));
        }
    };
};

} // namespace io::shared_codec

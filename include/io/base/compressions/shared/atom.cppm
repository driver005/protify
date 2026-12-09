module;

#include <cassert>

export module io_base_compressions:shared_atom;
import error;
import std;
import :shared_types;
import :shared_huffman;

export namespace io::shared_codec::raw {

template<std::unsigned_integral UInt = std::uint32_t, int Width = 4>
    requires DecodeWidth<Width>
class Atom
{
public:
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
    /**
     * @brief Encodes `data` as an HPACK/QPACK prefix integer (RFC 7541 §5.1).
     * @tparam Out output iterator receiving the encoded octets.
     * @tparam PrefixType prefix tag type, castable to `std::uint8_t`.
     * @param data integer to encode.
     * @param prefix_size prefix width in bits, 1 through 8.
     * @param prefix_data high bits OR'd into the first octet.
     * @param out output iterator, written one octet at a time.
     * @throws std::invalid_argument if `prefix_size` is outside [1, 8].
     */
    template<std::output_iterator<std::uint8_t> Out, typename PrefixType>
        requires CastableToUint8<PrefixType>
    static void encode_int(UInt data, std::uint8_t prefix_size, PrefixType prefix_data, Out out)
    {
        if (prefix_size < 1 || prefix_size > 8) {
            throw std::invalid_argument("prefix must be in range [1,8] (inclusive)");
        }

        // 2^N - 1
        const auto MAX_PREFIX = static_cast<std::uint32_t>((1U << prefix_size) - 1U);
        // Mask to clear prefix bits.
        const auto MASK = static_cast<std::uint8_t>(MAX_PREFIX);

        // Extract Enum type
        const std::uint8_t PREFIX = static_cast<std::uint8_t>(prefix_data);

        // if I < 2^N - 1, encode I on N bits
        //    else
        //        encode (2^N - 1) on N bits
        //        I = I - (2^N - 1)
        //        while I >= 128
        //             encode (I % 128 + 128) on 8 bits
        //             I = I / 128
        //        encode I on 8 bits
        if (data < MAX_PREFIX) {
            // Value fits in one octet, the function to calculate the max value is:  2 ^ prefix
            // - 1 (inclusive).
            *out++ = (PREFIX & ~MASK) | static_cast<std::uint8_t>(data);
        } else {
            // Value is exeds the limit of one octet. In the following we need to encode the
            // value in multiple octets.

            // Encode the prefix as well as the max value for the prefix (all bits of prefix
            // must be set to 1).
            *out++ = static_cast<std::uint8_t>(PREFIX | MASK);

            // Suvtract the max value of the prefix from the value, as we have already encoded
            // that part in the first octet.
            data -= MAX_PREFIX;

            // while data > 127 (2 ^ 7 - 1)
            while (data > 0x7F) {
                *out++ = static_cast<std::uint8_t>((data % 0x80) + 0x80);
                data >>= 7;
            }

            // Since the data is less than (2 ^ 7) we can be sure that the MSB is 0.
            *out++ = static_cast<std::uint8_t>(data);
        }
    }

    /**
     * @brief Decodes an HPACK/QPACK prefix integer, advancing `pos`.
     * @tparam PrefixOffset when nonzero, captures bits above the prefix as metadata.
     * @param data buffer to decode from.
     * @param pos cursor advanced past the consumed octets.
     * @param prefix_size prefix width in bits, 1 through 8.
     * @return decoded value plus any captured prefix metadata.
     * @throws std::invalid_argument if `prefix_size` is outside [1, 8].
     * @throws error::http::TruncatedDataError if `pos` is already past the end.
     * @throws error::http::IntegerDecodeError on truncated or overflowing input.
     */
    template<std::size_t PrefixOffset = 0>
    static DecodeIntResult<UInt>
    decode_int(std::span<const std::uint8_t> data, std::size_t& pos, std::uint8_t prefix_size)
    {
        if (prefix_size < 1 || prefix_size > 8) {
            throw std::invalid_argument{"prefix must be in range [1,8] (inclusive)"};
        }

        if (pos >= data.size()) {
            throw error::http::TruncatedDataError{};
        }

        const std::uint8_t FIRST_BYTE =
            data[pos++]; // FIXME(clang-tidy): unchecked operator[], consider .at()

        std::uint8_t prefix_metadata = 0;
        if constexpr (PrefixOffset > 0) {
            // Shift right to isolate the bits before the integer prefix
            prefix_metadata = static_cast<std::uint8_t>(FIRST_BYTE >> prefix_size);
        }
        // 2^N - 1
        const UInt MASK = static_cast<UInt>((1U << prefix_size) - 1U);

        // Read the data from the first octet, masking out the prefix bits.
        UInt value = static_cast<UInt>(FIRST_BYTE & MASK);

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
        if (value < MASK) {
            // Value is less than the max value of the prefix, so we can return it directly.
            return {value, prefix_metadata};
        }

        // Bit shift needed to align the bytes inside of uint32_t.
        std::uint8_t bit_shift = 0;
        constexpr std::uint8_t DIGITS = std::numeric_limits<UInt>::digits;

        while (true) {
            if (pos >= data.size()) {
                throw error::http::IntegerDecodeError{"truncated continuation"};
            }

            if (bit_shift >= DIGITS) {
                throw error::http::IntegerDecodeError{"overflow"};
            }

            const std::uint8_t CONTINUATION_BYTE =
                data[pos++]; // FIXME(clang-tidy): unchecked operator[], consider .at()

            // Get data execpt for the first continuation bit. Then shift into the correct
            // postion inside of the Uint and add to the value.
            const UInt SHIFTED = static_cast<UInt>(CONTINUATION_BYTE & 0x7FU) << bit_shift;

            // Check for overflow before adding the shifted value to the total value.
            // Clang and GCC only sorry!
            if (__builtin_add_overflow(value, SHIFTED, &value)) {
                throw error::http::IntegerDecodeError{"overflow"};
            }

            bit_shift += 7;

            // MSB = 0 → last continuation byte
            if (!(CONTINUATION_BYTE & 0x80U)) {
                break;
            }
        }

        return {value, prefix_metadata};
    };

    //   0   1   2   3   4   5   6   7
    // +---+---+---+---+---+---+---+---+
    // | H |    String Length (7+)     |
    // +---+---------------------------+
    // |  String Data (Length octets)  |
    // +-------------------------------+
    // H: Huffman flag (1 bit) –> 1 = Huffman-encoded | 0 = raw string
    static constexpr std::size_t MAX_LENGTH = 65'536;

    /**
     * @brief Writes an H-bit + length-prefixed string, Huffman-compressing when asked.
     * @tparam Out output iterator receiving the encoded bytes.
     * @param huffman coder to compress through, or null for a raw string.
     * @param str string to encode.
     * @param out output iterator for the length prefix and body.
     * @param prefix_size length-prefix width in bits, 7 by default.
     * @note Length is debug-asserted only; an oversized string wraps silently in release.
     */
    template<std::output_iterator<std::uint8_t> Out>
    static void encode_string(
        const huffman::Huffman<Width>* huffman,
        std::string_view str,
        Out out,
        std::uint8_t prefix_size = 7U
    )
    {
        if (huffman) {
            std::vector<std::uint8_t> encoded;
            encoded.reserve(((str.size() * 5) + 7) / 8);

            // TODO: implement Huffman by passing a ref via props which acts as flag isntead of
            // using use_huffman
            for (std::byte value: str |
                                      std::views::transform(
                                          [](char character)
                                          {
                                              return static_cast<std::byte>(character);
                                          }
                                      ) |
                                      huffman::Huffman<Width>::encode()) {
                encoded.push_back(static_cast<std::uint8_t>(value));
            }

            // TODO: wait for cpp26 and use std::narrowing_cast
            assert(encoded.size() <= std::numeric_limits<UInt>::max());
            // Write length then Huffman bytes directly into out.
            encode_int<Out>(encoded.size(), prefix_size, PrefixHelper::HUFFMAN_ENABLED, out);

            for (std::uint8_t byte: encoded) {
                *out++ = byte;
            }
        } else {
            // No Huffman coder passed in — write the length prefix with the H-bit cleared, then
            // the string's raw bytes, uncompressed.
            // TODO: wait for cpp26 and use std::narrowing_cast
            assert(str.size() <= std::numeric_limits<UInt>::max());
            encode_int<Out>(str.size(), prefix_size, PrefixHelper::HUFFMAN_DISABLED, out);

            for (std::uint8_t ch: str) {
                *out++ = ch;
            }
        }
    };

    /**
     * @brief Reads an H-bit + length-prefixed string, advancing `pos`.
     * @param huffman_coder coder used when the H-bit is set.
     * @param data buffer to decode from.
     * @param pos cursor advanced past the prefix and body.
     * @return decoded string bytes.
     * @throws error::http::TruncatedDataError if `pos` is already past the end.
     * @throws error::http::StringDecodeError if the length or body is out of bounds.
     */
    static std::string decode_string(
        const huffman::Huffman<Width>& huffman_coder,
        std::span<const std::uint8_t> data,
        std::size_t& pos
    )
    {
        if (pos >= data.size()) {
            throw error::http::TruncatedDataError{};
        }

        // Check the Huffman flag (H-bit) in the first byte.
        const bool HUFFMAN_FLAG =
            (data[pos] & 0x80) != 0; // FIXME(clang-tidy): unchecked operator[], consider .at()

        // String length is encoded as a 7-bit prefix integer.
        const auto LENGTH = decode_int(data, pos, 7U);

        if (LENGTH.value() > MAX_LENGTH) {
            throw error::http::StringDecodeError{"exceeds MAX_LENGTH"};
        }
        if (pos + LENGTH.value() > data.size()) {
            throw error::http::StringDecodeError("truncated string data");
        }

        // Get the string data as a span, then advance the position.
        std::span<const std::uint8_t> body = data.subspan(pos, LENGTH.value());
        pos += LENGTH.value();

        if (HUFFMAN_FLAG) {
            static_cast<void>(huffman_coder); // instance not needed — decode() is static, see below
            std::string decoded;
            for (char character: body |
                                     std::views::transform(
                                         [](std::uint8_t byte_value)
                                         {
                                             return static_cast<std::byte>(byte_value);
                                         }
                                     ) |
                                     huffman::Huffman<Width>::decode()) {
                decoded += character;
            }
            return decoded;
        }

        return {
            reinterpret_cast<const char*>(body.data()),
            body.size()
        }; // FIXME(clang-tidy): reinterpret_cast usage
    };
};

} // namespace io::shared_codec::raw

#include <gtest/gtest.h>

import std;
import io_base_compressions;
import error;
import interfaces;

namespace io::shared_codec::raw::tests {


TEST(Atom_encode_int_decode_int, single_octet_value_round_trips)
{
        std::vector<std::uint8_t> bytes;
        Atom<>{}.encode_int(10U, 5U, std::uint8_t{0}, std::back_inserter(bytes));

        EXPECT_TRUE((bytes.size() == 1));

        std::size_t pos = 0;
        auto result = Atom<>{}.decode_int(bytes, pos, 5U);
        EXPECT_TRUE((result.value() == 10U));
        EXPECT_TRUE((pos == 1U));
    
}

TEST(Atom_encode_int_decode_int, multi_octet_value_round_trips_RFC_7541_C_1_2_vector)
{
        std::vector<std::uint8_t> bytes;
        Atom<>{}.encode_int(1'337U, 5U, std::uint8_t{0}, std::back_inserter(bytes));

        EXPECT_TRUE((bytes.size() == 3));
        EXPECT_TRUE((bytes[0] == 0x1F));
        EXPECT_TRUE((bytes[1] == 0x9A));
        EXPECT_TRUE((bytes[2] == 0x0A));

        std::size_t pos = 0;
        auto result = Atom<>{}.decode_int(bytes, pos, 5U);
        EXPECT_TRUE((result.value() == 1'337U));
        EXPECT_TRUE((pos == 3U));
    
}

TEST(Atom_encode_int_decode_int, decode_int_captures_prefix_metadata_bits_when_PrefixOffset_0)
{
        // prefix_size=5, metadata bits = 0b011, value = 10 (< 2^5-1, single octet).
        std::vector<std::uint8_t> bytes{static_cast<std::uint8_t>((0x03U << 5) | 10U)};

        std::size_t pos = 0;
        auto result = Atom<>{}.decode_int<1>(bytes, pos, 5U);
        EXPECT_TRUE((result.value() == 10U));
        EXPECT_TRUE((result.is_static()));
        EXPECT_TRUE((result.is_never_indexed()));
    
}

TEST(Atom_encode_int_decode_int, encode_int_rejects_an_out_of_range_prefix_size)
{
        std::vector<std::uint8_t> bytes;
        EXPECT_THROW(([&]
                {
                    Atom<>{}.encode_int(1U, 0U, std::uint8_t{0}, std::back_inserter(bytes));
                }()), std::invalid_argument);
        EXPECT_THROW(([&]
                {
                    Atom<>{}.encode_int(1U, 9U, std::uint8_t{0}, std::back_inserter(bytes));
                }()), std::invalid_argument);
    
}

TEST(Atom_encode_int_decode_int, decode_int_rejects_an_out_of_range_prefix_size)
{
        std::vector<std::uint8_t> bytes{0x00};
        std::size_t pos = 0;
        EXPECT_THROW(([&]
                {
                    Atom<>{}.decode_int(bytes, pos, 0U);
                }()), std::invalid_argument);
    
}

TEST(Atom_encode_int_decode_int, decode_int_on_an_empty_buffer_throws_TruncatedDataError)
{
        std::vector<std::uint8_t> bytes;
        std::size_t pos = 0;
        EXPECT_THROW(([&]
                {
                    Atom<>{}.decode_int(bytes, pos, 5U);
                }()), error::http::TruncatedDataError);
    
}

TEST(Atom_encode_int_decode_int, decode_int_on_a_stream_with_no_terminal_continuation_byte_throws_IntegerDecodeError)
{
        // prefix_size=3 (MASK=7): first octet maxes the prefix, then five continuation
        // bytes all keep the high bit set, so the value never terminates and either
        // overflows UInt's bit width or runs off the end of the buffer — both raise
        // IntegerDecodeError.
        std::vector<std::uint8_t> bytes{0x07, 0x80, 0x80, 0x80, 0x80, 0x80};
        std::size_t pos = 0;
        EXPECT_THROW(([&]
                {
                    Atom<>{}.decode_int(bytes, pos, 3U);
                }()), error::http::IntegerDecodeError);
    
}

TEST(Atom_encode_string_decode_string, raw_string_round_trips_without_a_Huffman_coder)
{
        huffman::Huffman<4> coder;
        std::string original = "hello";

        std::vector<std::uint8_t> bytes;
        Atom<>{}.encode_string(nullptr, original, std::back_inserter(bytes));

        std::size_t pos = 0;
        std::string decoded = Atom<>{}.decode_string(coder, bytes, pos);

        EXPECT_TRUE((decoded == original));
        EXPECT_TRUE((pos == bytes.size()));
    
}

TEST(Atom_encode_string_decode_string, Huffman_encoded_string_round_trips)
{
        huffman::Huffman<4> coder;
        std::string original = "www.example.com";

        std::vector<std::uint8_t> bytes;
        Atom<>{}.encode_string(&coder, original, std::back_inserter(bytes));

        std::size_t pos = 0;
        std::string decoded = Atom<>{}.decode_string(coder, bytes, pos);

        EXPECT_TRUE((decoded == original));
        EXPECT_TRUE((pos == bytes.size()));
    
}

TEST(Atom_encode_string_decode_string, decode_string_on_an_empty_buffer_throws_TruncatedDataError)
{
        huffman::Huffman<4> coder;
        std::vector<std::uint8_t> bytes;
        std::size_t pos = 0;
        EXPECT_THROW(([&]
                {
                    Atom<>{}.decode_string(coder, bytes, pos);
                }()), error::http::TruncatedDataError);
    
}

TEST(Atom_encode_string_decode_string, decode_string_rejects_a_length_exceeding_MAX_LENGTH)
{
        huffman::Huffman<4> coder;
        std::vector<std::uint8_t> bytes;
        Atom<>{}.encode_int(70'000U, 7U, PrefixHelper::HUFFMAN_DISABLED, std::back_inserter(bytes));

        std::size_t pos = 0;
        EXPECT_THROW(([&]
                {
                    Atom<>{}.decode_string(coder, bytes, pos);
                }()), error::http::StringDecodeError);
    
}

} // namespace io::shared_codec::raw::tests

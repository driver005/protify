#include <gtest/gtest.h>

import std;
import io_base_compressions;
import error;
import interfaces;

namespace io::shared_codec::huffman::tests {


TEST(Huffman_encode_decode, round_trips_an_empty_string)
{
        std::string original;
        std::vector<std::byte> byte_view;

        std::vector<std::byte> encoded;
        for (std::byte value: byte_view | Huffman<4>{}.encode()) {
            encoded.push_back(value);
        }
        EXPECT_TRUE((encoded.empty()));

        std::string decoded;
        for (char character: encoded | Huffman<4>{}.decode()) {
            decoded += character;
        }
        EXPECT_TRUE((decoded == original));
    
}

TEST(Huffman_encode_decode, round_trips_a_short_ASCII_string)
{
        std::string original = "hello world";
        std::vector<std::byte> byte_view;
        for (char character: original) {
            byte_view.push_back(static_cast<std::byte>(character));
        }

        std::vector<std::byte> encoded;
        for (std::byte value: byte_view | Huffman<4>{}.encode()) {
            encoded.push_back(value);
        }

        std::string decoded;
        for (char character: encoded | Huffman<4>{}.decode()) {
            decoded += character;
        }
        EXPECT_TRUE((decoded == original));
    
}

TEST(Huffman_encode_decode, matches_the_RFC_7541_C_4_1_known_encoding_for_www_example_com)
{
        std::string original = "www.example.com";
        std::vector<std::byte> byte_view;
        for (char character: original) {
            byte_view.push_back(static_cast<std::byte>(character));
        }

        std::vector<std::byte> encoded;
        for (std::byte value: byte_view | Huffman<4>{}.encode()) {
            encoded.push_back(value);
        }

        std::vector<std::byte> expected{
            std::byte{0xF1},
            std::byte{0xE3},
            std::byte{0xC2},
            std::byte{0xE5},
            std::byte{0xF2},
            std::byte{0x3A},
            std::byte{0x6B},
            std::byte{0xA0},
            std::byte{0xAB},
            std::byte{0x90},
            std::byte{0xF4},
            std::byte{0xFF}
        };
        // Wrapping in std::ranges::equal() keeps the comparison a plain bool.
        EXPECT_TRUE((std::ranges::equal(encoded, expected)));
    
}

TEST(Huffman_encode_decode, decoding_an_all_ones_stream_throws_HuffmanDecodeError)
{
        std::vector<std::byte>
            garbage{std::byte{0xFF}, std::byte{0xFF}, std::byte{0xFF}, std::byte{0xFF}};

        EXPECT_THROW(([&]
                {
                    std::string decoded;
                    for (char character: garbage | Huffman<4>{}.decode()) {
                        decoded += character;
                    }
                }()), error::http::HuffmanDecodeError);
    
}

} // namespace io::shared_codec::huffman::tests

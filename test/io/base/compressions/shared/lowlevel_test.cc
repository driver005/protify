#include <gtest/gtest.h>

import std;
import io_base_compressions;
import error;
import interfaces;

namespace io::shared_codec::lowlevel::tests {


TEST(EncodeIntView_EncodeIntAdaptor, single_octet_value)
{
        EncodeIntView<std::uint32_t> view{10U, 5U, std::uint8_t{0}};

        EXPECT_TRUE((view.size() == 1));
        std::vector<std::byte> bytes(view.begin(), view.end());
        EXPECT_TRUE((bytes.size() == 1));
        // Comparing via std::to_integer keeps this a plain integer comparison instead of
        // relying on a diagnostic printer for std::byte.
        EXPECT_TRUE((std::to_integer<int>(bytes[0]) == 10));
    
}

TEST(EncodeIntView_EncodeIntAdaptor, multi_octet_value_matches_the_RFC_7541_C_1_2_known_vector)
{
        auto view = 1'337U | EncodeIntAdaptor<std::uint32_t>{5U, std::uint8_t{0}};

        EXPECT_TRUE((view.size() == 3));
        std::vector<std::byte> bytes(view.begin(), view.end());
        EXPECT_TRUE((bytes.size() == 3));
        EXPECT_TRUE((std::to_integer<int>(bytes[0]) == 0x1F));
        EXPECT_TRUE((std::to_integer<int>(bytes[1]) == 0x9A));
        EXPECT_TRUE((std::to_integer<int>(bytes[2]) == 0x0A));
    
}

TEST(DecodeIntAdaptor, round_trips_through_EncodeIntAdaptor)
{
        auto encoded_view = 1'337U | EncodeIntAdaptor<std::uint32_t>{5U, std::uint8_t{0}};
        std::vector<std::byte> bytes(encoded_view.begin(), encoded_view.end());

        auto result = bytes | DecodeIntAdaptor<std::uint32_t>{5U};
        EXPECT_TRUE((result.value() == 1'337U));
        EXPECT_TRUE((result.consumed() == 3U));
    
}

TEST(DecodeIntAdaptor, captures_prefix_metadata_bits_when_PrefixOffset_0)
{
        // prefix_size=5, metadata bits = 0b01 (is_static), value = 10 (single octet).
        std::vector<std::byte> bytes{std::byte{static_cast<std::uint8_t>((0x01U << 5) | 10U)}};

        auto result = bytes | DecodeIntAdaptor<std::uint32_t, 1>{5U};
        EXPECT_TRUE((result.value() == 10U));
        EXPECT_TRUE((result.is_static()));
        EXPECT_TRUE((not result.is_never_indexed()));
    
}

TEST(DecodeIntAdaptor, rejects_an_out_of_range_prefix_size)
{
        std::vector<std::byte> bytes{std::byte{0x00}};
        EXPECT_THROW(([&]
                {
                    auto result = bytes | DecodeIntAdaptor<std::uint32_t>{0U};
                }()), std::invalid_argument);
    
}

TEST(DecodeIntAdaptor, an_empty_range_throws_TruncatedDataError)
{
        std::vector<std::byte> bytes;
        EXPECT_THROW(([&]
                {
                    auto result = bytes | DecodeIntAdaptor<std::uint32_t>{5U};
                }()), error::http::TruncatedDataError);
    
}

TEST(DecodeIntAdaptor, a_stream_with_no_terminal_continuation_byte_throws_IntegerDecodeError)
{
        std::vector<std::byte> bytes{
            std::byte{0x07},
            std::byte{0x80},
            std::byte{0x80},
            std::byte{0x80},
            std::byte{0x80},
            std::byte{0x80}
        };
        EXPECT_THROW(([&]
                {
                    auto result = bytes | DecodeIntAdaptor<std::uint32_t>{3U};
                }()), error::http::IntegerDecodeError);
    
}

TEST(EncodeStringAdaptor_DecodeStringAdaptor, raw_round_trip_through_the_pipe_adaptors)
{
        std::string original = "hello";
        auto byte_view = original | std::views::transform(
                                        [](char character)
                                        {
                                            return static_cast<std::byte>(character);
                                        }
                                    );

        std::vector<std::byte> encoded;
        for (std::byte value: byte_view | EncodeStringAdaptor<4>{false}) {
            encoded.push_back(value);
        }

        auto [decoded, consumed] = encoded | DecodeStringAdaptor<4>{};
        EXPECT_TRUE((decoded == original));
        EXPECT_TRUE((consumed == encoded.size()));
    
}

TEST(EncodeStringAdaptor_DecodeStringAdaptor, the_huffman_encode_flag_is_currently_a_no_op_output_is_identical_either_way)
{
        std::string original = "hello";
        auto byte_view = original | std::views::transform(
                                        [](char character)
                                        {
                                            return static_cast<std::byte>(character);
                                        }
                                    );

        std::vector<std::byte> raw_encoded;
        for (std::byte value: byte_view | EncodeStringAdaptor<4>{false}) {
            raw_encoded.push_back(value);
        }
        std::vector<std::byte> flagged_encoded;
        for (std::byte value: byte_view | EncodeStringAdaptor<4>{true}) {
            flagged_encoded.push_back(value);
        }

        // Wrapping in std::ranges::equal() keeps the comparison a plain bool.
        EXPECT_TRUE((std::ranges::equal(raw_encoded, flagged_encoded)));
    
}

TEST(EncodeStringAdaptor_DecodeStringAdaptor, DecodeStringAdaptor_huffman_decodes_the_body_when_the_H_bit_is_set)
{
        std::string original = "www.example.com";
        auto byte_view = original | std::views::transform(
                                        [](char character)
                                        {
                                            return static_cast<std::byte>(character);
                                        }
                                    );

        std::vector<std::byte> huffman_body;
        for (std::byte value: byte_view | huffman::HuffmanEncodeAdaptor{}) {
            huffman_body.push_back(value);
        }

        std::vector<std::byte> data;
        auto length_view = static_cast<std::uint32_t>(huffman_body.size()) |
                           EncodeIntAdaptor<std::uint32_t>{7U, PrefixHelper::HUFFMAN_ENABLED};
        for (std::byte value: length_view) {
            data.push_back(value);
        }
        data.insert(data.end(), huffman_body.begin(), huffman_body.end());

        auto [decoded, consumed] = data | DecodeStringAdaptor<4>{};
        EXPECT_TRUE((decoded == original));
        EXPECT_TRUE((consumed == data.size()));
    
}

TEST(EncodeStringAdaptor_DecodeStringAdaptor, an_empty_range_throws_TruncatedDataError)
{
        std::vector<std::byte> data;
        EXPECT_THROW(([&]
                {
                    auto result = data | DecodeStringAdaptor<4>{};
                }()), error::http::TruncatedDataError);
    
}

} // namespace io::shared_codec::lowlevel::tests

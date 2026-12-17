#include <gtest/gtest.h>

import std;
import io_base_compressions;
import error;
import interfaces;

namespace io::shared_codec::tests {


TEST(ByteCodec_big_endian, write_read_round_trip_for_a_32_bit_value)
{
        std::array<std::byte, 4> buffer{};
        ByteCodec<std::uint32_t>{}.write_big_endian(buffer, 0x01'02'03'04U);

        EXPECT_TRUE((buffer[0] == std::byte{0x01}));
        EXPECT_TRUE((buffer[1] == std::byte{0x02}));
        EXPECT_TRUE((buffer[2] == std::byte{0x03}));
        EXPECT_TRUE((buffer[3] == std::byte{0x04}));

        EXPECT_TRUE((ByteCodec<std::uint32_t>{}.read_big_endian(buffer) == 0x01'02'03'04U));
    
}

TEST(ByteCodec_big_endian, write_read_round_trip_for_a_16_bit_value)
{
        std::array<std::byte, 2> buffer{};
        ByteCodec<std::uint16_t>{}.write_big_endian(buffer, 0xBE'EFU);

        EXPECT_TRUE((ByteCodec<std::uint16_t>{}.read_big_endian(buffer) == 0xBE'EFU));
    
}

TEST(ByteCodec_big_endian, read_tolerates_fewer_bytes_than_sizeof_UInt_missing_bytes_don_t_contribute)
{
        std::array<std::byte, 2> buffer{std::byte{0x00}, std::byte{0x2A}};
        EXPECT_TRUE((ByteCodec<std::uint32_t>{}.read_big_endian(buffer) == 0x2AU));
    
}

TEST(ByteCodec_big_endian, read_throws_when_given_more_bytes_than_sizeof_UInt)
{
        std::array<std::byte, 5> buffer{};
        EXPECT_ANY_THROW(([&]
            {
                std::ignore = ByteCodec<std::uint32_t>{}.read_big_endian(buffer);
            }()));
    
}

TEST(ByteCodec_varint, N_1_byte_bucket_round_trip_for_a_value_under_64)
{
        std::array<std::byte, 8> buffer{};
        ByteCodec<std::uint32_t>{}.write_varint(buffer, 42U);

        auto [value, length] = ByteCodec<std::uint32_t>{}.read_varint(buffer);
        EXPECT_TRUE((value == 42U));
        EXPECT_TRUE((length == 1));
    
}

TEST(ByteCodec_varint, N_2_byte_bucket_round_trip_for_a_value_under_16384)
{
        std::array<std::byte, 8> buffer{};
        ByteCodec<std::uint32_t>{}.write_varint(buffer, 1'000U);

        auto [value, length] = ByteCodec<std::uint32_t>{}.read_varint(buffer);
        EXPECT_TRUE((value == 1'000U));
        EXPECT_TRUE((length == 2));
    
}

TEST(ByteCodec_varint, N_4_byte_bucket_round_trip_for_a_value_under_2_30)
{
        std::array<std::byte, 8> buffer{};
        ByteCodec<std::uint32_t>{}.write_varint(buffer, 100'000U);

        auto [value, length] = ByteCodec<std::uint32_t>{}.read_varint(buffer);
        EXPECT_TRUE((value == 100'000U));
        EXPECT_TRUE((length == 4));
    
}

TEST(ByteCodec_varint, N_8_byte_bucket_round_trip_for_a_value_at_or_above_2_30)
{
        std::array<std::byte, 8> buffer{};
        ByteCodec<std::uint64_t>{}.write_varint(buffer, 5'000'000'000ULL);

        auto [value, length] = ByteCodec<std::uint64_t>{}.read_varint(buffer);
        EXPECT_TRUE((value == 5'000'000'000ULL));
        EXPECT_TRUE((length == 8));
    
}

TEST(ByteCodec_varint, reading_an_empty_range_bails_out_with_0_0)
{
        std::array<std::byte, 0> buffer{};
        auto [value, length] = ByteCodec<std::uint32_t>{}.read_varint(buffer);
        EXPECT_TRUE((value == 0U));
        EXPECT_TRUE((length == 0));
    
}

} // namespace io::shared_codec::tests

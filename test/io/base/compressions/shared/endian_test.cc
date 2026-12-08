#include <gtest/gtest.h>

import std;
import io_base_compressions;
import error;
import interfaces;

namespace io::shared_codec::endian::tests {


TEST(BigEndianView, writes_a_32_bit_value_as_4_big_endian_bytes)
{
        BigEndianView<std::ranges::empty_view<std::byte>, std::uint32_t> view{0x01'02'03'04U};
        std::vector<std::byte> bytes(view.begin(), view.end());

        EXPECT_TRUE((bytes.size() == 4));
        EXPECT_TRUE((bytes[0] == std::byte{0x01}));
        EXPECT_TRUE((bytes[1] == std::byte{0x02}));
        EXPECT_TRUE((bytes[2] == std::byte{0x03}));
        EXPECT_TRUE((bytes[3] == std::byte{0x04}));
    
}

TEST(BigEndian_read_write_adaptors, round_trips_a_value_through_write_then_read)
{
        std::uint32_t original = 0xDE'AD'BE'EFU;
        auto encoded = WriteBigEndianAdaptor<std::uint32_t>{original}();
        std::vector<std::byte> bytes(encoded.begin(), encoded.end());

        EXPECT_TRUE((bytes.size() == 4));
        EXPECT_TRUE((ReadBigEndianAdaptor<std::uint32_t>{}(bytes) == original));
    
}

TEST(BigEndian_read_write_adaptors, reading_an_empty_range_yields_0)
{
        std::vector<std::byte> empty_bytes;
        EXPECT_TRUE((ReadBigEndianAdaptor<std::uint32_t>{}(empty_bytes) == 0U));
    
}

TEST(BigEndian_read_write_adaptors, reading_more_bytes_than_UInt_can_hold_throws)
{
        std::vector<std::byte> too_many(5, std::byte{0});
        EXPECT_THROW(([&]
                {
                    ReadBigEndianAdaptor<std::uint32_t>{}(too_many);
                }()), std::runtime_error);
    
}

TEST(VariantEndian_read_write_adaptors, small_values_encode_to_1_byte_and_round_trip)
{
        std::uint32_t original = 10U; // < 2^6, fits the 1-byte class
        auto encoded = WriteVariantEndianAdaptor<std::uint32_t>{original}();
        std::vector<std::byte> bytes(encoded.begin(), encoded.end());

        EXPECT_TRUE((bytes.size() == 1));
        EXPECT_TRUE((ReadVariantEndianAdaptor<std::uint32_t>{}(bytes) == original));
    
}

TEST(VariantEndian_read_write_adaptors, mid_range_values_encode_to_2_bytes_and_round_trip)
{
        std::uint32_t original = 1'000U; // >= 2^6, < 2^14 -> 2-byte class
        auto encoded = WriteVariantEndianAdaptor<std::uint32_t>{original}();
        std::vector<std::byte> bytes(encoded.begin(), encoded.end());

        EXPECT_TRUE((bytes.size() == 2));
        EXPECT_TRUE((ReadVariantEndianAdaptor<std::uint32_t>{}(bytes) == original));
    
}

TEST(VariantEndian_read_write_adaptors, large_values_encode_to_4_bytes_and_round_trip)
{
        std::uint32_t original = 100'000U; // >= 2^14, < 2^30 -> 4-byte class
        auto encoded = WriteVariantEndianAdaptor<std::uint32_t>{original}();
        std::vector<std::byte> bytes(encoded.begin(), encoded.end());

        EXPECT_TRUE((bytes.size() == 4));
        EXPECT_TRUE((ReadVariantEndianAdaptor<std::uint32_t>{}(bytes) == original));
    
}

} // namespace io::shared_codec::endian::tests

#include <gtest/gtest.h>

import std;
import io_quic;

namespace quic::tests {


TEST(varint_len_varint_encode_varint_decode, round_trips_every_length_class_boundary)
{
        for (VarInt value:
             {VarInt{0},
              VarInt{63},
              VarInt{64},
              VarInt{16'383},
              VarInt{16'384},
              VarInt{1'073'741'823},
              VarInt{1'073'741'824},
              VARINT_MAX}) {
            std::array<std::byte, 8> buf{};
            auto len = QuicVarInt::encode(buf.data(), value);
            EXPECT_TRUE((len == QuicVarInt::len(value)));

            auto [decoded, consumed] = QuicVarInt::decode(buf.data(), buf.size());
            EXPECT_TRUE((consumed == len));
            EXPECT_TRUE((decoded == value));
        }
    
}

TEST(varint_len_varint_encode_varint_decode, varint_len_picks_the_smallest_width_for_each_RFC_9000_bucket)
{
        EXPECT_TRUE((QuicVarInt::len(0) == 1));
        EXPECT_TRUE((QuicVarInt::len(63) == 1));
        EXPECT_TRUE((QuicVarInt::len(64) == 2));
        EXPECT_TRUE((QuicVarInt::len(16'383) == 2));
        EXPECT_TRUE((QuicVarInt::len(16'384) == 4));
        EXPECT_TRUE((QuicVarInt::len(1'073'741'823) == 4));
        EXPECT_TRUE((QuicVarInt::len(1'073'741'824) == 8));
    
}

TEST(varint_len_varint_encode_varint_decode, varint_decode_on_an_empty_buffer_returns_the_0_0_invalid_sentinel)
{
        auto [value, consumed] = QuicVarInt::decode(nullptr, 0);
        EXPECT_TRUE((value == 0));
        EXPECT_TRUE((consumed == 0));
    
}

TEST(varint_len_varint_encode_varint_decode, varint_decode_on_a_truncated_buffer_returns_the_0_0_invalid_sentinel)
{
        std::array<std::byte, 8> buf{};
        QuicVarInt::encode(buf.data(), VarInt{16'384}); // needs 4 bytes
        auto [value, consumed] = QuicVarInt::decode(buf.data(), 2);
        EXPECT_TRUE((value == 0));
        EXPECT_TRUE((consumed == 0));
    
}

TEST(stream_is_uni_stream_is_bidi, bit_0x2_distinguishes_unidirectional_from_bidirectional_streams)
{
        EXPECT_TRUE((QuicStream::is_bidi(0)));
        EXPECT_TRUE((not QuicStream::is_uni(0)));
        EXPECT_TRUE((QuicStream::is_uni(2)));
        EXPECT_TRUE((not QuicStream::is_bidi(2)));
    
}

TEST(ConnectionId, default_constructed_CID_has_zero_length)
{
        ConnectionId cid;
        EXPECT_TRUE((cid.len == 0));
        EXPECT_TRUE((cid.view().empty()));
    
}

TEST(ConnectionId, constructing_from_bytes_copies_them_in_and_sets_the_length)
{
        std::array<std::uint8_t, 4> raw{0x01, 0x02, 0x03, 0x04};
        ConnectionId cid{raw};

        EXPECT_TRUE((cid.len == 4));
        EXPECT_TRUE((std::ranges::equal(cid.view(), raw)));
    
}

TEST(ConnectionId, equality_compares_length_and_bytes)
{
        std::array<std::uint8_t, 3> raw{0xAA, 0xBB, 0xCC};
        ConnectionId first{raw};
        ConnectionId second{raw};
        ConnectionId empty;

        EXPECT_TRUE((first == second));
        EXPECT_TRUE((not(first == empty)));
    
}

TEST(ConnectionId, hex_renders_lowercase_two_digit_per_byte_encoding)
{
        std::array<std::uint8_t, 2> raw{0xDE, 0xAD};
        ConnectionId cid{raw};
        EXPECT_TRUE((cid.hex() == "dead"));
    
}

TEST(ConnectionId, std_hash_specialization_is_usable_in_an_unordered_set)
{
        std::array<std::uint8_t, 2> raw{0x01, 0x02};
        ConnectionId cid{raw};

        std::unordered_set<ConnectionId, std::hash<ConnectionId>> set;
        set.insert(cid);
        EXPECT_TRUE((set.contains(cid)));
    
}

TEST(ByteReader, reads_bytes_and_varints_sequentially_advancing_the_cursor)
{
        std::array<std::byte, 8> buf{};
        ByteWriter writer{buf};
        EXPECT_TRUE((writer.write_u8(0x7A)));
        EXPECT_TRUE((writer.write_varint(300)));

        ByteReader reader{writer.written_span()};
        EXPECT_TRUE((reader.pos() == 0));

        std::uint8_t peeked = 0;
        EXPECT_TRUE((reader.peek_u8(peeked)));
        EXPECT_TRUE((peeked == 0x7A));
        EXPECT_TRUE((reader.pos() == 0)); // peek doesn't consume

        std::uint8_t byte_value = 0;
        EXPECT_TRUE((reader.read_u8(byte_value)));
        EXPECT_TRUE((byte_value == 0x7A));

        VarInt decoded = 0;
        EXPECT_TRUE((reader.read_varint(decoded)));
        EXPECT_TRUE((decoded == 300));
        EXPECT_TRUE((reader.empty()));
    
}

TEST(ByteReader, read_u8_read_varint_fail_cleanly_on_an_empty_buffer)
{
        std::array<std::byte, 0> empty_buf{};
        ByteReader reader{empty_buf};

        std::uint8_t byte_value = 0;
        EXPECT_TRUE((not reader.read_u8(byte_value)));

        VarInt decoded = 0;
        EXPECT_TRUE((not reader.read_varint(decoded)));
    
}

TEST(ByteReader, read_bytes_skip_rest_behave_around_the_cursor)
{
        std::array<std::byte, 4> buf{std::byte{1}, std::byte{2}, std::byte{3}, std::byte{4}};
        ByteReader reader{buf};

        auto first_two = reader.read_bytes(2);
        EXPECT_TRUE((first_two.size() == 2));
        EXPECT_TRUE((reader.remaining() == 2));

        EXPECT_TRUE((reader.skip(1)));
        EXPECT_TRUE((reader.rest().size() == 1));

        // Asking for more than remains fails without moving the cursor.
        EXPECT_TRUE((reader.read_bytes(5).empty()));
        EXPECT_TRUE((not reader.skip(5)));
    
}

TEST(ByteWriter, write_u8_write_bytes_reserve_fail_cleanly_when_out_of_room)
{
        std::array<std::byte, 2> buf{};
        ByteWriter writer{buf};

        EXPECT_TRUE((writer.write_u8(1)));
        EXPECT_TRUE((writer.write_u8(2)));
        EXPECT_TRUE((not writer.write_u8(3))); // full
        EXPECT_TRUE((writer.written() == 2));
        EXPECT_TRUE((writer.remaining() == 0));
    
}

TEST(ByteWriter, write_bytes_is_all_or_nothing)
{
        std::array<std::byte, 2> buf{};
        ByteWriter writer{buf};

        std::array<std::byte, 3> too_big{};
        EXPECT_TRUE((not writer.write_bytes(too_big)));
        EXPECT_TRUE((writer.written() == 0)); // nothing partially written
    
}

TEST(ByteWriter, reserve_carves_out_writable_space_and_advances_the_cursor)
{
        std::array<std::byte, 4> buf{};
        ByteWriter writer{buf};

        auto slot = writer.reserve(2);
        EXPECT_TRUE((slot.size() == 2));
        EXPECT_TRUE((writer.written() == 2));
        EXPECT_TRUE((writer.reserve(10).empty()));
    
}

} // namespace quic::tests

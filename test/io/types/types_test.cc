#include <gtest/gtest.h>

import std;
import io_types;

namespace io::types::tests {


TEST(StreamState, formats_every_enumerator_to_its_human_readable_name)
{
        using enum io::types::StreamState;

        EXPECT_TRUE((std::format("{}", IDLE) == "Idle"));
        EXPECT_TRUE((std::format("{}", OPEN) == "Open"));
        EXPECT_TRUE((std::format("{}", HALF_CLOSED_LOCAL) == "HalfClosedLocal"));
        EXPECT_TRUE((std::format("{}", HALF_CLOSED_REMOTE) == "HalfClosedRemote"));
        EXPECT_TRUE((std::format("{}", CLOSED) == "Closed"));
        EXPECT_TRUE((std::format("{}", RESERVED_LOCAL) == "ReservedLocal"));
        EXPECT_TRUE((std::format("{}", RESERVED_REMOTE) == "ReservedRemote"));
    
}

TEST(StreamState, unknown_value_falls_back_to_UNKNOWN)
{
        auto bogus = static_cast<io::types::StreamState>(255);
        EXPECT_TRUE((std::format("{}", bogus) == "UNKNOWN"));
    
}

TEST(FrameType, formats_every_enumerator_to_its_wire_format_name)
{
        using enum io::types::FrameType;

        EXPECT_TRUE((std::format("{}", DATA) == "DATA"));
        EXPECT_TRUE((std::format("{}", HEADERS) == "HEADERS"));
        EXPECT_TRUE((std::format("{}", PRIORITY) == "PRIORITY (DEPRECATED)"));
        EXPECT_TRUE((std::format("{}", RST_STREAM) == "RST_STREAM"));
        EXPECT_TRUE((std::format("{}", SETTINGS) == "SETTINGS"));
        EXPECT_TRUE((std::format("{}", PUSH_PROMISE) == "PUSH_PROMISE"));
        EXPECT_TRUE((std::format("{}", PING) == "PING"));
        EXPECT_TRUE((std::format("{}", GOAWAY) == "GOAWAY"));
        EXPECT_TRUE((std::format("{}", WINDOW_UPDATE) == "WINDOW_UPDATE"));
        EXPECT_TRUE((std::format("{}", CONTINUATION) == "CONTINUATION"));
    
}

TEST(FrameType, unknown_value_falls_back_to_UNKNOWN)
{
        auto bogus = static_cast<io::types::FrameType>(255);
        EXPECT_TRUE((std::format("{}", bogus) == "UNKNOWN"));
    
}

TEST(FrameType, wire_values_match_RFC_9113_11_2_assigned_numbers)
{
        using enum io::types::FrameType;

        EXPECT_TRUE((std::to_underlying(DATA) == 0x0));
        EXPECT_TRUE((std::to_underlying(HEADERS) == 0x1));
        EXPECT_TRUE((std::to_underlying(PRIORITY) == 0x2));
        EXPECT_TRUE((std::to_underlying(RST_STREAM) == 0x3));
        EXPECT_TRUE((std::to_underlying(SETTINGS) == 0x4));
        EXPECT_TRUE((std::to_underlying(PUSH_PROMISE) == 0x5));
        EXPECT_TRUE((std::to_underlying(PING) == 0x6));
        EXPECT_TRUE((std::to_underlying(GOAWAY) == 0x7));
        EXPECT_TRUE((std::to_underlying(WINDOW_UPDATE) == 0x8));
        EXPECT_TRUE((std::to_underlying(CONTINUATION) == 0x9));
    
}

TEST(Flags, flag_bit_values_match_RFC_9113_wire_layout)
{
        EXPECT_TRUE((io::types::Flags::END_STREAM == 0x01));
        EXPECT_TRUE((io::types::Flags::ACK == 0x01));
        EXPECT_TRUE((io::types::Flags::END_HEADERS == 0x04));
        EXPECT_TRUE((io::types::Flags::PADDED == 0x08));
        EXPECT_TRUE((io::types::Flags::PRIORITY == 0x20));
    
}

} // namespace io::types::tests

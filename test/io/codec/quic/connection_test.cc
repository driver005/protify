#include <gtest/gtest.h>

import std;
import io_quic;

namespace quic::tests {


TEST(Connection, starts_Handshaking_not_connected)
{
        Connection conn{nullptr};
        EXPECT_TRUE((conn.state() == ConnState::Handshaking));
        EXPECT_TRUE((not conn.connected()));
        EXPECT_TRUE((conn.native() == nullptr));
    
}

TEST(Connection, stream_operations_fail_closed_before_the_handshake_completes)
{
        Connection conn{nullptr};

        EXPECT_TRUE((conn.open_stream() == UINT64_MAX));

        std::array<std::byte, 4> data{};
        EXPECT_TRUE((not conn.send_stream(data)));
        EXPECT_TRUE((not conn.write_stream(0, data)));
    
}

TEST(Connection, on_connected_on_stream_just_replace_the_stored_callbacks_no_invocation_without_a_tick)
{
        Connection conn{nullptr};
        bool connected_fired = false;
        conn.on_connected(
            [&connected_fired]
            {
                connected_fired = true;
            }
        );
        conn.on_stream([](std::uint64_t, std::vector<std::byte>, bool) {});

        EXPECT_TRUE((not connected_fired));
    
}

} // namespace quic::tests

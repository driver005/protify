#include <gtest/gtest.h>

import std;
import io_layer_http2;
import io_types;
import io_buffering;
import shared;
import error;
import interfaces;
import io_base_compressions;

namespace io::layer::http2::tests {


using types::Flags;
using types::FrameType;
using types::StreamState;

TEST(StreamStateMachine_basics, starts_IDLE_and_remembers_its_stream_id)
{
        StreamStateMachine machine{5};

        EXPECT_TRUE((machine.id() == 5U));
        EXPECT_TRUE((machine.get_state() == StreamState::IDLE));
        EXPECT_TRUE((not machine.is_open()));
        EXPECT_TRUE((not machine.is_closed()));
    
}

TEST(StreamStateMachine_IDLE_transitions, HEADERS_without_END_STREAM_opens_the_stream)
{
        StreamStateMachine machine{1};
        auto state = machine.advance(FrameType::HEADERS, 0, false);

        EXPECT_TRUE((state == StreamState::OPEN));
        EXPECT_TRUE((machine.is_open()));
    
}

TEST(StreamStateMachine_IDLE_transitions, HEADERS_with_END_STREAM_half_closes_local_or_remote_depending_on_who_sent_it)
{
        StreamStateMachine local_sender{1};
        auto local_state = local_sender.advance(FrameType::HEADERS, Flags::END_STREAM, true);
        EXPECT_TRUE((local_state == StreamState::HALF_CLOSED_LOCAL));

        StreamStateMachine remote_sender{3};
        auto remote_state = remote_sender.advance(FrameType::HEADERS, Flags::END_STREAM, false);
        EXPECT_TRUE((remote_state == StreamState::HALF_CLOSED_REMOTE));
    
}

TEST(StreamStateMachine_IDLE_transitions, PUSH_PROMISE_reserves_the_stream_direction_depending_on_who_sent_it)
{
        StreamStateMachine local_push{2};
        EXPECT_TRUE((local_push.advance(FrameType::PUSH_PROMISE, 0, true) == StreamState::RESERVED_LOCAL));

        StreamStateMachine remote_push{4};
        EXPECT_TRUE((remote_push.advance(FrameType::PUSH_PROMISE, 0, false) == StreamState::RESERVED_REMOTE));
    
}

TEST(StreamStateMachine_IDLE_transitions, anything_else_on_an_idle_stream_is_a_protocol_error)
{
        StreamStateMachine machine{1};
        EXPECT_THROW(([&]
                {
                    std::ignore = machine.advance(FrameType::DATA, 0, false);
                }()), error::http::ConnectionError);
    
}

TEST(StreamStateMachine_OPEN_transitions, stays_open_without_END_STREAM)
{
        StreamStateMachine machine{1};
        machine.advance(FrameType::HEADERS, 0, false);

        auto state = machine.advance(FrameType::DATA, 0, false);
        EXPECT_TRUE((state == StreamState::OPEN));
    
}

TEST(StreamStateMachine_OPEN_transitions, END_STREAM_half_closes_local_when_we_sent_it_remote_when_the_peer_did)
{
        StreamStateMachine sender{1};
        sender.advance(FrameType::HEADERS, 0, false);
        EXPECT_TRUE((sender.advance(FrameType::DATA, Flags::END_STREAM, true) ==
            StreamState::HALF_CLOSED_LOCAL));

        StreamStateMachine receiver{3};
        receiver.advance(FrameType::HEADERS, 0, false);
        EXPECT_TRUE((receiver.advance(FrameType::DATA, Flags::END_STREAM, false) ==
            StreamState::HALF_CLOSED_REMOTE));
    
}

TEST(StreamStateMachine_HALF_CLOSED_LOCAL_transitions, sending_DATA_HEADERS_while_half_closed_local_is_a_stream_error)
{
        StreamStateMachine machine{1};
        machine.advance(FrameType::HEADERS, Flags::END_STREAM, true);
        EXPECT_TRUE((machine.get_state() == StreamState::HALF_CLOSED_LOCAL));

        EXPECT_THROW(([&]
                {
                    std::ignore = machine.advance(FrameType::DATA, 0, true);
                }()), error::http::StreamError);
    
}

TEST(StreamStateMachine_HALF_CLOSED_LOCAL_transitions, receiving_END_STREAM_closes_the_stream)
{
        StreamStateMachine machine{1};
        machine.advance(FrameType::HEADERS, Flags::END_STREAM, true);

        auto state = machine.advance(FrameType::DATA, Flags::END_STREAM, false);
        EXPECT_TRUE((state == StreamState::CLOSED));
        EXPECT_TRUE((machine.is_closed()));
    
}

TEST(StreamStateMachine_HALF_CLOSED_LOCAL_transitions, receiving_without_END_STREAM_stays_half_closed_local)
{
        StreamStateMachine machine{1};
        machine.advance(FrameType::HEADERS, Flags::END_STREAM, true);

        auto state = machine.advance(FrameType::WINDOW_UPDATE, 0, false);
        EXPECT_TRUE((state == StreamState::HALF_CLOSED_LOCAL));
    
}

TEST(StreamStateMachine_HALF_CLOSED_REMOTE_transitions, receiving_DATA_HEADERS_while_half_closed_remote_is_a_stream_error)
{
        StreamStateMachine machine{1};
        machine.advance(FrameType::HEADERS, Flags::END_STREAM, false);
        EXPECT_TRUE((machine.get_state() == StreamState::HALF_CLOSED_REMOTE));

        EXPECT_THROW(([&]
                {
                    std::ignore = machine.advance(FrameType::HEADERS, 0, false);
                }()), error::http::StreamError);
    
}

TEST(StreamStateMachine_HALF_CLOSED_REMOTE_transitions, sending_END_STREAM_closes_the_stream)
{
        StreamStateMachine machine{1};
        machine.advance(FrameType::HEADERS, Flags::END_STREAM, false);

        auto state = machine.advance(FrameType::DATA, Flags::END_STREAM, true);
        EXPECT_TRUE((state == StreamState::CLOSED));
    
}

TEST(StreamStateMachine_RESERVED_transitions, reserved_local_our_follow_up_HEADERS_moves_to_half_closed_remote)
{
        StreamStateMachine machine{2};
        machine.advance(FrameType::PUSH_PROMISE, 0, true);

        auto state = machine.advance(FrameType::HEADERS, 0, true);
        EXPECT_TRUE((state == StreamState::HALF_CLOSED_REMOTE));
    
}

TEST(StreamStateMachine_RESERVED_transitions, reserved_local_peer_WINDOW_UPDATE_RST_STREAM_tolerated_anything_else_errors)
{
        StreamStateMachine machine{2};
        machine.advance(FrameType::PUSH_PROMISE, 0, true);

        auto state = machine.advance(FrameType::WINDOW_UPDATE, 0, false);
        EXPECT_TRUE((state == StreamState::RESERVED_LOCAL));

        StreamStateMachine other{4};
        other.advance(FrameType::PUSH_PROMISE, 0, true);
        EXPECT_THROW(([&]
                {
                    std::ignore = other.advance(FrameType::DATA, 0, false);
                }()), error::http::ConnectionError);
    
}

TEST(StreamStateMachine_RESERVED_transitions, reserved_remote_peer_s_follow_up_HEADERS_moves_to_half_closed_local)
{
        StreamStateMachine machine{2};
        machine.advance(FrameType::PUSH_PROMISE, 0, false);

        auto state = machine.advance(FrameType::HEADERS, 0, false);
        EXPECT_TRUE((state == StreamState::HALF_CLOSED_LOCAL));
    
}

TEST(StreamStateMachine_RESERVED_transitions, reserved_remote_our_WINDOW_UPDATE_RST_STREAM_tolerated_anything_else_errors)
{
        StreamStateMachine machine{2};
        machine.advance(FrameType::PUSH_PROMISE, 0, false);

        auto state = machine.advance(FrameType::WINDOW_UPDATE, 0, true);
        EXPECT_TRUE((state == StreamState::RESERVED_REMOTE));

        StreamStateMachine other{4};
        other.advance(FrameType::PUSH_PROMISE, 0, false);
        EXPECT_THROW(([&]
                {
                    std::ignore = other.advance(FrameType::DATA, 0, true);
                }()), error::http::ConnectionError);
    
}

TEST(StreamStateMachine_CLOSED_transitions, post_close_WINDOW_UPDATE_RST_STREAM_from_the_peer_are_tolerated)
{
        StreamStateMachine machine{1};
        machine.advance(FrameType::HEADERS, Flags::END_STREAM, true);
        machine.advance(FrameType::DATA, Flags::END_STREAM, false);
        EXPECT_TRUE((machine.is_closed()));

        auto state = machine.advance(FrameType::WINDOW_UPDATE, 0, false);
        EXPECT_TRUE((state == StreamState::CLOSED));
    
}

TEST(StreamStateMachine_CLOSED_transitions, DATA_HEADERS_from_the_peer_on_a_closed_stream_is_a_connection_error)
{
        StreamStateMachine machine{1};
        machine.advance(FrameType::HEADERS, Flags::END_STREAM, true);
        machine.advance(FrameType::DATA, Flags::END_STREAM, false);

        EXPECT_THROW(([&]
                {
                    std::ignore = machine.advance(FrameType::DATA, 0, false);
                }()), error::http::ConnectionError);
    
}

TEST(StreamStateMachine_PRIORITY_RST_STREAM_special_casing, PRIORITY_never_drives_a_transition_in_any_state)
{
        StreamStateMachine machine{1};
        EXPECT_TRUE((machine.advance(FrameType::PRIORITY, 0, false) == StreamState::IDLE));

        machine.advance(FrameType::HEADERS, 0, false);
        EXPECT_TRUE((machine.advance(FrameType::PRIORITY, 0, false) == StreamState::OPEN));
    
}

TEST(StreamStateMachine_PRIORITY_RST_STREAM_special_casing, RST_STREAM_always_slams_straight_to_CLOSED_once_the_stream_isn_t_idle)
{
        StreamStateMachine machine{1};
        machine.advance(FrameType::HEADERS, 0, false);

        auto state = machine.advance(FrameType::RST_STREAM, 0, false);
        EXPECT_TRUE((state == StreamState::CLOSED));
    
}

TEST(StreamStateMachine_PRIORITY_RST_STREAM_special_casing, RST_STREAM_against_a_never_opened_idle_stream_is_a_protocol_violation)
{
        StreamStateMachine machine{1};
        EXPECT_THROW(([&]
                {
                    std::ignore = machine.advance(FrameType::RST_STREAM, 0, false);
                }()), error::http::ConnectionError);
    
}

TEST(StreamStateMachine_capability_checks, can_send_data_can_receive_data_reflect_OPEN_and_the_matching_half_closed_state)
{
        StreamStateMachine open_machine{1};
        open_machine.advance(FrameType::HEADERS, 0, false);
        EXPECT_TRUE((open_machine.can_send_data()));
        EXPECT_TRUE((open_machine.can_receive_data()));

        StreamStateMachine half_closed_local{3};
        half_closed_local.advance(FrameType::HEADERS, Flags::END_STREAM, true);
        EXPECT_TRUE((not half_closed_local.can_send_data()));
        EXPECT_TRUE((half_closed_local.can_receive_data()));

        StreamStateMachine half_closed_remote{5};
        half_closed_remote.advance(FrameType::HEADERS, Flags::END_STREAM, false);
        EXPECT_TRUE((half_closed_remote.can_send_data()));
        EXPECT_TRUE((not half_closed_remote.can_receive_data()));
    
}

} // namespace io::layer::http2::tests

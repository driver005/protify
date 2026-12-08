#include <gtest/gtest.h>

import std;
import io_base_leverage;

namespace io::base::leverage::tests {


// Context and every Leverager<Context> specialization in this file need a live io_uring ring to
// do anything meaningful — not unit-testable in isolation, skipped here. PendingOp is a plain
// value type with no syscalls involved, so that's covered for real.

TEST(PendingOp, fields_round_trip_through_their_setters_getters)
{
        PendingOp op;
        int buffer = 0;
        op.set_buffer(&buffer);
        op.set_buffer_size(128);
        op.set_offset(64);
        op.set_op_type(3);

        EXPECT_TRUE((op.get_buffer() == &buffer));
        EXPECT_TRUE((op.get_buffer_size() == 128));
        EXPECT_TRUE((op.get_offset() == 64));
        EXPECT_TRUE((op.get_op_type() == 3));
    
}

TEST(PendingOp, starts_with_a_null_buffer_zeroed_size_offset_op_type)
{
        PendingOp op;

        EXPECT_TRUE((op.get_buffer() == nullptr));
        EXPECT_TRUE((op.get_buffer_size() == 0));
        EXPECT_TRUE((op.get_offset() == 0));
        EXPECT_TRUE((op.get_op_type() == 0));
    
}

TEST(PendingOp, stashed_callback_fires_with_the_value_it_s_invoked_with)
{
        PendingOp op;
        int seen = 0;
        op.set_callback(
            [&seen](int result)
            {
                seen = result;
            }
        );

        op.get_callback()(42);

        EXPECT_TRUE((seen == 42));
    
}

} // namespace io::base::leverage::tests

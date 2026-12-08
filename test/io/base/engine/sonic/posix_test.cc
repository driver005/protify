#include <gtest/gtest.h>

import std;
import io_base_engine;
import io_base_leverage;
import io_buffering;
import shared;
import interfaces;
import error;

namespace io::base::socket::tests {


// closesocket()/ioctlsocket()/set_non_blocking_impl() all need a live socket fd to do anything
// meaningful — not unit-testable in isolation, skipped here. get_error_code() just reads back
// thread-local errno, no syscall involved, so that's covered for real.

TEST(get_error_code, reflects_whatever_errno_currently_holds)
{
        errno = EINVAL;
        EXPECT_TRUE((get_error_code() == EINVAL));

        errno = EAGAIN;
        EXPECT_TRUE((get_error_code() == EAGAIN));

        errno = 0;
        EXPECT_TRUE((get_error_code() == 0));
    
}

} // namespace io::base::socket::tests

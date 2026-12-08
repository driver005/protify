#include <gtest/gtest.h>

import std;
import io_base_engine;
import io_base_leverage;
import io_buffering;
import shared;
import interfaces;
import error;

namespace io::base::socket::tests {


TEST(socket_consts, DEBUG_is_off_by_default)
{
        EXPECT_TRUE((not DEBUG));
    
}

TEST(socket_consts, IS_WINDOWS_matches_the_platform_this_was_compiled_for)
{
    #ifdef _WIN32
        EXPECT_TRUE((IS_WINDOWS));
    #else
        EXPECT_TRUE((not IS_WINDOWS));
    #endif
    
}

#ifndef _WIN32
TEST(socket_consts, INVALID_SOCKET_and_SOCKET_ERROR_are_both_1_on_posix)
{
        EXPECT_TRUE((INVALID_SOCKET == -1));
        EXPECT_TRUE((SOCKET_ERROR == -1));
    
}

#endif

} // namespace io::base::socket::tests

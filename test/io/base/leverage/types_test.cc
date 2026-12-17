#include <gtest/gtest.h>

import std;
import io_base_leverage;

namespace io::base::leverage::tests {


// Leverager<SharedContext> itself needs a live io_uring ring (or IOCP on win32) to do anything
// meaningful, so it's not unit-testable in isolation — skipped here. panic()/Panic{}.on_err()/
// VerbosePrinter::enabled() are pure logic with no syscalls involved, so those are covered for real.

TEST(leverage_panic, panic_on_err_does_not_throw_on_a_non_negative_result)
{
        EXPECT_NO_THROW(([]
            {
                Panic{}.on_err("op", 0);
            }()));
        EXPECT_NO_THROW(([]
            {
                Panic{}.on_err("op", 42);
            }()));
    
}

TEST(leverage_panic, panic_on_err_throws_std_system_error_on_a_negative_result)
{
        EXPECT_THROW(([]
                {
                    Panic{}.on_err("op", -1);
                }()), std::system_error);
    
}

TEST(leverage_panic, panic_on_err_swallows_EAGAIN_when_ignore_eagain_is_set)
{
        EXPECT_NO_THROW(([]
            {
                Panic{}.on_err("op", -EAGAIN, true);
            }()));
    
}

TEST(leverage_panic, panic_on_err_still_throws_EAGAIN_when_ignore_eagain_is_not_set)
{
        EXPECT_THROW(([]
                {
                    Panic{}.on_err("op", -EAGAIN, false);
                }()), std::system_error);
    
}

TEST(leverage_panic, panic_itself_always_throws_std_system_error)
{
        EXPECT_THROW(([]
                {
                    Panic{}("boom", EINVAL);
                }()), std::system_error);
    
}

TEST(leverage_verbose, verbose_enabled_is_compiled_off_by_default)
{
        EXPECT_TRUE((not VerbosePrinter::enabled()));
    
}

} // namespace io::base::leverage::tests

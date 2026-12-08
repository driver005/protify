#include <gtest/gtest.h>

#ifdef SIZE_MAX
#undef SIZE_MAX
#endif

import std;
import io_base_compressions;
import error;
import interfaces;

namespace io::shared_codec::tests {


TEST(shared_codec_consts, SIZE_MAX_is_the_all_bits_set_sentinel_for_std_size_t)
{
        EXPECT_TRUE((SIZE_MAX == std::numeric_limits<std::size_t>::max()));
    
}

TEST(shared_codec_consts, ENTRY_OVERHEAD_and_DEFAULT_MAX_TABLE_SIZE_hold_their_documented_values)
{
        EXPECT_TRUE((ENTRY_OVERHEAD == 32));
        EXPECT_TRUE((DEFAULT_MAX_TABLE_SIZE == 4'096));
    
}

} // namespace io::shared_codec::tests

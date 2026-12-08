#include <gtest/gtest.h>

import contract;

using namespace contract;

TEST(ContractConsts, BiasFlag)
{
    EXPECT_EQ(BIAS_FLAG, 0x80'00'00'00'00'00'00'00ULL);
    EXPECT_EQ((BIAS_FLAG & (BIAS_FLAG - 1)), 0U);
}

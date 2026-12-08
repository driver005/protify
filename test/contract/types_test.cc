#include <gtest/gtest.h>

import contract;

using namespace contract;

TEST(ContractStateOperators, OrCombines)
{
    auto combined = ContractState::SCHEDULED | ContractState::EXECUTING;
    EXPECT_EQ(
        std::to_underlying(combined),
        (std::to_underlying(ContractState::SCHEDULED) |
         std::to_underlying(ContractState::EXECUTING))
    );
}

TEST(ContractStateOperators, AndIsolates)
{
    auto combined = ContractState::SCHEDULED | ContractState::EXECUTING;
    EXPECT_EQ((combined & ContractState::SCHEDULED), ContractState::SCHEDULED);
    EXPECT_EQ((combined & ContractState::RELEASED), ContractState::IDLE);
}

TEST(ContractStateOperators, NotInverts)
{
    auto inverted = ~ContractState::IDLE;
    EXPECT_EQ(std::to_underlying(inverted), static_cast<std::uint8_t>(~std::uint8_t{0}));
}

TEST(ContractStateFormatter, Idle)
{
    EXPECT_EQ(std::format("{}", ContractState::IDLE), "IDLE");
}

TEST(ContractStateFormatter, SingleFlag)
{
    EXPECT_EQ(std::format("{}", ContractState::SCHEDULED), "SCHEDULED");
}

TEST(ContractStateFormatter, CombinedFlags)
{
    auto combined = ContractState::SCHEDULED | ContractState::RELEASED;
    EXPECT_EQ(std::format("{}", combined), "SCHEDULED|RELEASED");
}

TEST(Worker, DefaultIsIdle)
{
    Worker worker;
    EXPECT_TRUE(worker.is_idle());
    EXPECT_FALSE(worker.is_scheduled());
    EXPECT_FALSE(worker.is_released());
    worker();
}

TEST(Worker, ScheduledRunsCallable)
{
    int calls = 0;
    Worker worker{
        [&calls]
        {
            ++calls;
        },
        ContractState::SCHEDULED
    };
    EXPECT_TRUE(worker.is_scheduled());
    worker();
    EXPECT_EQ(calls, 1);
}

TEST(Worker, AddRemoveFlags)
{
    Worker worker{[] {}, ContractState::IDLE};
    worker.add_flags(ContractState::SCHEDULED);
    EXPECT_TRUE(worker.is_scheduled());
    worker.remove_flags(ContractState::SCHEDULED);
    EXPECT_FALSE(worker.is_scheduled());
}

TEST(Worker, ScheduleReportsChange)
{
    Worker worker{[] {}, ContractState::IDLE};
    EXPECT_TRUE(worker.schedule());
    EXPECT_FALSE(worker.schedule());
}

TEST(Worker, TryClaimExecutionOnce)
{
    Worker worker{[] {}, ContractState::SCHEDULED};
    EXPECT_TRUE(worker.try_claim_execution());
    EXPECT_FALSE(worker.is_scheduled());
    EXPECT_TRUE(worker.has_any(ContractState::EXECUTING));
    EXPECT_FALSE(worker.try_claim_execution());
}

TEST(Worker, CompleteExecutionReturnsIdle)
{
    Worker worker{[] {}, ContractState::SCHEDULED};
    worker.try_claim_execution();
    worker.complete_execution();
    EXPECT_FALSE(worker.has_any(ContractState::EXECUTING));
    EXPECT_TRUE(worker.is_idle());
}

TEST(Worker, CompareExchange)
{
    Worker worker{[] {}, ContractState::IDLE};
    auto expected = ContractState::IDLE;
    EXPECT_TRUE(worker.compare_exchange(expected, ContractState::SCHEDULED));
    EXPECT_TRUE(worker.is_scheduled());

    auto stale_expected = ContractState::IDLE;
    EXPECT_FALSE(worker.compare_exchange(stale_expected, ContractState::EXECUTING));
    EXPECT_EQ(stale_expected, ContractState::SCHEDULED);
}

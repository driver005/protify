#include <gtest/gtest.h>

import std;
import io_base_leverage;

#include <liburing.h>

namespace liburing::leverage_uring_tests {


TEST(liburing_constants, enomem_mirrors_the_ENOMEM_errno_macro)
{
        EXPECT_TRUE((::liburing::enomem == ENOMEM));
    
}

TEST(liburing_constants, opcode_constants_mirror_their_IORING_OP_macros)
{
        EXPECT_TRUE((liburing::OP_READ == IORING_OP_READ));
        EXPECT_TRUE((liburing::OP_WRITE == IORING_OP_WRITE));
        EXPECT_TRUE((liburing::OP_SYNC_FILE_RANGE == IORING_OP_SYNC_FILE_RANGE));
    
}

// for_each_cqe() drives the io_uring_for_each_cqe macro purely off ring->cq's head/tail/mask/
// cqes pointers — none of that needs a live kernel ring, so a hand-built io_uring struct with
// stack-backed cq storage exercises the real iteration logic without a single syscall (a live
// ring, per Leverager's own test-skip note in io/base/leverage/types.cppm, is
// off-limits in this shared test binary).
TEST(liburing_for_each_cqe, walks_every_ready_cqe_from_head_to_tail)
{
        std::array<io_uring_cqe, 4> cqes{};
        cqes[0].res = 10;
        cqes[1].res = 20;
        cqes[2].res = 30;

        unsigned head = 0;
        unsigned tail = 3; // three cqes ready
        io_uring ring{};
        ring.cq.khead = &head;
        ring.cq.ktail = &tail;
        ring.cq.ring_mask = 3; // 4-entry ring, mask = size - 1
        ring.cq.cqes = cqes.data();

        std::vector<int> seen;
        liburing::for_each_cqe(
            &ring,
            [&](io_uring_cqe* cqe)
            {
                seen.push_back(cqe->res);
            }
        );

        EXPECT_TRUE((seen.size() == 3));
        EXPECT_TRUE((seen[0] == 10));
        EXPECT_TRUE((seen[1] == 20));
        EXPECT_TRUE((seen[2] == 30));
    
}

TEST(liburing_for_each_cqe, an_empty_ring_head_tail_never_invokes_func)
{
        std::array<io_uring_cqe, 4> cqes{};
        unsigned head = 5;
        unsigned tail = 5; // nothing ready
        io_uring ring{};
        ring.cq.khead = &head;
        ring.cq.ktail = &tail;
        ring.cq.ring_mask = 3;
        ring.cq.cqes = cqes.data();

        int calls = 0;
        liburing::for_each_cqe(
            &ring,
            [&](io_uring_cqe*)
            {
                ++calls;
            }
        );

        EXPECT_TRUE((calls == 0));
    
}

TEST(liburing_for_each_cqe, head_wraps_around_the_ring_mask_once_it_exceeds_the_buffer_size)
{
        std::array<io_uring_cqe, 4> cqes{};
        cqes[2].res = 77; // slot (6 & 3) == 2

        unsigned head = 6;
        unsigned tail = 7;
        io_uring ring{};
        ring.cq.khead = &head;
        ring.cq.ktail = &tail;
        ring.cq.ring_mask = 3;
        ring.cq.cqes = cqes.data();

        std::vector<int> seen;
        liburing::for_each_cqe(
            &ring,
            [&](io_uring_cqe* cqe)
            {
                seen.push_back(cqe->res);
            }
        );

        EXPECT_TRUE((seen.size() == 1));
        EXPECT_TRUE((seen[0] == 77));
    
}

} // namespace liburing::leverage_uring_tests

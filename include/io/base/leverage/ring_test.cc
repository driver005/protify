#include <cerrno>
#include <cstdio>

import std;
import io_base_leverage;

namespace {

/**
 * @brief Real-ring round trip: queue one NOP, submit, wait, and require the callback to run.
 *
 * This is the only test that actually talks to io_uring. The suites inside uring.cppm build a
 * synthetic `io_uring` struct and exercise CQE iteration only, so they cannot catch a broken
 * queue setup, a lost submission, or a missing completion drain.
 */
int run()
{
    using io::base::leverage::Context;
    using io::base::leverage::Leverager;

    std::unique_ptr<Leverager<Context>> leverager;
    try {
        leverager = std::make_unique<Leverager<Context>>(8);
    } catch (const std::system_error& error) {
        // A sandbox may forbid io_uring outright (EPERM/ENOSYS). That is an environment
        // limitation, not a ring bug, so report it as a skip instead of a failure.
        if (error.code().value() == EPERM || error.code().value() == ENOSYS) {
            std::printf("SKIP: io_uring unavailable in this environment (%s)\n", error.what());
            return 0;
        }
        std::printf("FAIL: ring setup threw: %s\n", error.what());
        return 1;
    }

    bool completed = false;
    int result = -1;

    leverager->yield(
        [&](int res)
        {
            result = res;
            completed = true;
        }
    );
    leverager->run();

    if (!completed) {
        std::puts("FAIL: NOP completion callback never ran");
        return 1;
    }
    if (result != 0) {
        std::printf("FAIL: NOP completion result was %d, expected 0\n", result);
        return 1;
    }

    std::puts("PASS: io_uring NOP round trip completed");
    return 0;
}

} // namespace

int main()
{
    return run();
}

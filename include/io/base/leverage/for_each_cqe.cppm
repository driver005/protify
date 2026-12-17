module;

#include <liburing.h>

export module io_base_leverage:for_each_cqe;

import std;
import :uring_api;

export namespace liburing {

/** @brief Stateless adapter over liburing's cqe loop macro. */
class ForEachCqe
{
public:
    template<typename Func>
    void operator()(io_uring* ring, Func&& func) const
    { // NOLINT(cppcoreguidelines-missing-std-forward) — func is called once per cqe in a loop;
      // forwarding it would use-after-move on the second call
        io_uring_cqe* cqe = nullptr;
        unsigned head = 0;

        // walk every cqe that's currently ready on the ring and hand each one off to func — head
        // is just the macro's internal iterator slot, nothing callers need to touch. func is
        // invoked once per cqe, so it must be called as an lvalue each time rather than forwarded
        // (forwarding a forwarding-reference repeatedly in a loop is a genuine use-after-move
        // risk).
        io_uring_for_each_cqe(ring, head, cqe)
        {
            func(cqe);
        }
    }
};

} // namespace liburing

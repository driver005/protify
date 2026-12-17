export module shared:this_handler;

import std;
import :handler_interface;

export namespace shared::this_handler {

// FIXME(clang-tidy): cppcoreguidelines-avoid-non-const-global-variables — this thread_local
// slot is the whole point (it's rebound elsewhere to attach/detach the calling thread's handler
// context), so it can't be made const without breaking that binding.
thread_local inline HandlerInterface* current = nullptr;

// FIXME(clang-tidy): cppcoreguidelines-avoid-non-const-global-variables — mutated alongside
// `current` whenever a thread's handler context is (re)bound; can't be const for the same
// reason.
thread_local inline std::uint32_t current_id = std::numeric_limits<std::uint32_t>::max();

inline void shedule()
{
    // Guard clause — nothing bound to this thread means there's no handler to schedule,
    // so throw loud instead of quietly no-oping.
    if (current == nullptr) {
        throw std::runtime_error(
            std::format(
                "No current contract context for scheduling in thread `{}`",
                std::this_thread::get_id()
            )
        );
    }

    // Context's live — hand off to the bound handler's real schedule call.
    current->schedule(current_id);
}

inline void deschedule()
{
    // Same guard as shedule() — no bound handler on this thread, nothing to deschedule.
    if (current == nullptr) {
        throw std::runtime_error(
            std::format(
                "No current contract context for descheduling in thread `{}`",
                std::this_thread::get_id()
            )
        );
    }

    // Bet, forward straight to the bound handler's deschedule.
    current->deschedule(current_id);
}

inline void release()
{
    // Guard clause: can't release a handler that isn't bound to this thread.
    if (current == nullptr) {
        throw std::runtime_error(
            std::format(
                "No current contract context for releaseing in thread `{}`",
                std::this_thread::get_id()
            )
        );
    }

    // All good — tear it down for real through the bound handler.
    current->release(current_id);
}

} // namespace shared::this_handler

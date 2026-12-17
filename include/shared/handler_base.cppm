export module shared:handler_base;

import std;
import :handler_types;
import :handler_template;
import :handler_controller;

export namespace shared {

class HandlerBase
{
public:
    /** @brief Virtual dtor; base-pointer cleanup covers the rest. */
    virtual ~HandlerBase() = default;
    HandlerBase() = default;
    HandlerBase(const HandlerBase&) = delete;
    HandlerBase& operator=(const HandlerBase&) = delete;
    HandlerBase(HandlerBase&&) = delete;
    HandlerBase& operator=(HandlerBase&&) = delete;

    /**
     * @brief Identifies this handler by name, used when creating it.
     * @return the handler's name.
     */
    [[nodiscard]] virtual std::string_view get_name() const noexcept = 0;

    /**
     * @brief Binds this handler's hooks to a controller and returns a live handler.
     * @tparam TController the controller type doing the binding.
     * @tparam Args extra args forwarded through to `TController::create()`.
     * @param controller the controller that spins up the runtime handler object.
     * @param args extra args forwarded through to `controller.create()`.
     * @return whatever `HandlerTemplate`-conforming object `create()` hands back.
     */
    template<HandlerController TController, typename... Args>
    auto create(TController& controller, Args&&... args) -> HandlerTemplate auto
    {
        return controller.create(
            get_name(),
            on_execute(),
            on_released(),
            on_error(),
            std::forward<Args>(args)...
        );
    }

    /**
     * @brief The work this handler runs once scheduled.
     * @return the callable invoked to do the real work.
     */
    virtual WorkerFunction on_execute() = 0;

    /**
     * @brief Optional cleanup hook that runs after the handler wraps up.
     * @note Defaults to nullptr; override only when there is real cleanup to do.
     * @return the release callback, or nullptr when there is nothing to clean up.
     */
    virtual ReleaseFunction on_released() noexcept
    {
        return nullptr;
    }

    /**
     * @brief Optional hook for exceptions thrown mid-execution.
     * @note Defaults to nullptr, meaning the exception propagates rather than being swallowed.
     * @return the error handler, or nullptr when this handler does not override it.
     */
    virtual ErrorHandler on_error()
    {
        return nullptr;
    }
};


} // namespace shared

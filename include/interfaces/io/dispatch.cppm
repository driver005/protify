export module interfaces:io_dispatch;

import std;
import :io_request;
import :io_response;

export namespace interfaces::io {

/**
 * @brief Mutates a response into its final state.
 * @note Only the protocol layer invokes it, after re-proving the stream is alive.
 * @note Handlers never see a live `IResponse&`, only build these closures.
 */
using ResponseWriter = std::move_only_function<void(IResponse&)>;

/**
 * @brief Handed to a pending handler's continuation so it can publish its result later.
 * @note The protocol layer applies the supplied writer once the stream is re-proven alive.
 */
using ResponseCompleter = std::function<void(ResponseWriter)>;

/**
 * @brief What a handler hands back: done now, or done later.
 * @warning Default-constructed means ready, since void handlers are synchronous by definition.
 */
class DispatchResult
{
public:
    /**
     * @brief Starter for a pending result's continuation.
     * @note Invoked immediately, on the same stack, by the protocol layer.
     */
    using OnReady = std::move_only_function<void(ResponseCompleter)>;

    /**
     * @brief Default ctor: ready by construction, see the class warning.
     */
    DispatchResult() noexcept = default;
    /**
     * @brief Move ctor; `OnReady` is not copyable, so neither is this.
     */
    DispatchResult(DispatchResult&&) noexcept = default;
    /**
     * @brief Move assignment, matching the move ctor.
     */
    DispatchResult& operator=(DispatchResult&&) noexcept = default;
    /**
     * @brief Deleted: `OnReady` is a `std::move_only_function`, so copies are off the table.
     */
    DispatchResult(const DispatchResult&) = delete;
    /**
     * @brief Deleted for the same non-copyable reason.
     */
    DispatchResult& operator=(const DispatchResult&) = delete;
    /**
     * @brief Default dtor; `OnReady` already cleans itself up.
     */
    ~DispatchResult() = default;

    /**
     * @brief Builds a ready result: the handler finished and `res` is final.
     * @return a ready `DispatchResult`.
     */
    [[nodiscard]] static DispatchResult ready() noexcept
    {
        return {};
    }

    /**
     * @brief Builds a pending result whose real completion arrives later.
     * @param on_ready invoked immediately by `subscribe()`, handed the completer to call once.
     * @return a pending `DispatchResult`.
     */
    [[nodiscard]] static DispatchResult pending(OnReady on_ready)
    {
        DispatchResult result;
        result.m_on_ready = std::move(on_ready);
        return result;
    }

    /**
     * @brief Whether this result is ready rather than pending.
     * @return true when `res` is final and safe to send now.
     */
    [[nodiscard]] bool is_ready() const noexcept
    {
        return !m_on_ready;
    }

    /**
     * @brief Starts the pending continuation; a no-op when already ready.
     * @param complete the completer the async continuation must invoke exactly once.
     */
    void subscribe(ResponseCompleter complete) &&
    {
        if (!m_on_ready) {
            return;
        }
        auto on_ready = std::move(m_on_ready);
        m_on_ready = nullptr;
        on_ready(std::move(complete));
    }

private:
    OnReady m_on_ready{};
};

/**
 * @brief Type-erased handler taking `(IRequest&, IResponse&)` and returning a `DispatchResult`.
 * @warning Void-returning handlers are adapted to `ready()`; existing routes keep compiling.
 */
class DispatchFunction
{
public:
    /**
     * @brief Default ctor; calling an empty one throws `std::bad_function_call`.
     */
    DispatchFunction() noexcept = default;

    /**
     * @brief Null ctor: same empty state, just spelled `nullptr` at the call site.
     */
    DispatchFunction(std::nullptr_t) noexcept {} // NOLINT(google-explicit-constructor)

    /**
     * @brief Wraps any callable matching `(IRequest&, IResponse&)`.
     * @param fn the callable to wrap; a void return is adapted to `DispatchResult::ready()`.
     * @tparam Fn the callable type being wrapped.
     */
    template<typename Fn>
        requires(
            !std::same_as<std::remove_cvref_t<Fn>, DispatchFunction> &&
            std::invocable<std::remove_cvref_t<Fn>&, IRequest&, IResponse&>
        )
    DispatchFunction(Fn&& fn) // NOLINT(google-explicit-constructor)
        :
        m_fn{wrap(std::forward<Fn>(fn))}
    {
    }

    /**
     * @brief Runs the wrapped handler.
     * @param req the inbound request.
     * @param res the response to populate; final on return only when the result is ready.
     * @return the handler's dispatch result.
     */
    DispatchResult operator()(IRequest& req, IResponse& res) const
    {
        return m_fn(req, res);
    }

    /**
     * @brief Whether an actual handler is wrapped.
     * @return true if non-empty.
     */
    explicit operator bool() const noexcept
    {
        return static_cast<bool>(m_fn);
    }

private:
    using Erased = std::function<DispatchResult(IRequest&, IResponse&)>;

    /**
     * @brief Wraps `fn` into the erased signature, adapting void handlers to `ready()`.
     * @param fn the callable to wrap.
     * @return the erased, uniform-signature callable.
     */
    template<typename Fn>
    static Erased wrap(Fn&& fn)
    {
        using Target = std::remove_cvref_t<Fn>;
        using Result = std::invoke_result_t<Target&, IRequest&, IResponse&>;
        if constexpr (std::is_void_v<Result>) {
            // Legacy void handler — synchronous by definition, always ready().
            return Erased{
                [target = Target{std::forward<Fn>(fn)}](IRequest& req, IResponse& res) mutable
                    -> DispatchResult
                {
                    target(req, res);
                    return DispatchResult::ready();
                }
            };
        } else {
            static_assert(
                std::convertible_to<Result, DispatchResult>,
                "a handler must return void or interfaces::io::DispatchResult"
            );
            return Erased{
                [target = Target{std::forward<Fn>(fn)}](IRequest& req, IResponse& res) mutable
                    -> DispatchResult
                {
                    return target(req, res);
                }
            };
        }
    }

    Erased m_fn;
};

} // namespace interfaces::io

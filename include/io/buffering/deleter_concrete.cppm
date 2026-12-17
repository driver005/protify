export module io_buffering:deleter_concrete;

import std;
import :deleter_internal;

export namespace io::buffering {

template<std::invocable Action>
class DeleterConcreteInternal final : public DeleterInternal
{
public:
    Action m_action;

    /**
     * @brief Wraps `action` by move; ref count starts at 1.
     * @param action callable to wrap.
     */
    explicit DeleterConcreteInternal(Action&& action) :
        m_action(std::move(action))
    {
    }

    /** @brief Invokes the wrapped action. */
    void destroy() noexcept override
    {
        m_action();
    }
};
} // namespace io::buffering

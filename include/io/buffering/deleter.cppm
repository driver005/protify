export module io_buffering:deleter;

import std;
import :deleter_internal;
import :deleter_concrete;

export namespace io::buffering {

class Deleter
{
public:
    /** @brief Builds an empty deleter with no action. */
    Deleter() :
        m_internal{nullptr}
    {
    }

    /**
     * @brief Wraps `action` in a heap-allocated `ConcreteInternal`.
     * @tparam Action invocable cleanup type.
     * @param action callable to own.
     */
    template<std::invocable Action>
    explicit Deleter(Action&& action) :
        m_internal(new DeleterConcreteInternal<Action>(std::forward<Action>(action)))
    {
    }

    /**
     * @brief Shares ownership, bumping the ref count.
     * @param other deleter to share with.
     */
    Deleter(const Deleter& other) noexcept :
        m_internal(other.m_internal)
    {
        if (m_internal != nullptr) {
            ++m_internal->m_ref_count;
        }
    }

    /**
     * @brief Steals `other`'s pointer.
     * @param other deleter left empty afterwards.
     */
    Deleter(Deleter&& other) noexcept :
        m_internal(std::exchange(other.m_internal, nullptr))
    {
    }

    /**
     * @brief Shares ownership with `other`.
     * @param other deleter to copy from.
     * @return `*this`, now sharing ownership.
     */
    Deleter& operator=(const Deleter& other) noexcept
    {
        Deleter temp(other);
        std::swap(m_internal, temp.m_internal);
        return *this;
    }

    /**
     * @brief Steals `other`'s pointer.
     * @param other deleter left empty afterwards.
     * @return `*this`.
     */
    Deleter& operator=(Deleter&& other) noexcept
    {
        std::swap(m_internal, other.m_internal);
        return *this;
    }

    /** @brief Drops this reference, firing the action if it was the last. */
    ~Deleter() noexcept
    {
        release();
    }

    /**
     * @brief Drops the ref count and destroys the action at zero.
     * @warning Not thread-safe; the count is a plain `int`, so lock externally.
     */
    void release() noexcept
    {
        // No-op on an empty deleter. Otherwise drop the ref count — lowkey only the caller that
        // brings it to zero actually fires the action and frees the internal state, everyone
        // else just walks away.
        if ((m_internal != nullptr) && --m_internal->m_ref_count == 0) {
            m_internal->destroy();
            delete m_internal;
        }
    }

    /**
     * @brief Reports whether an action is held.
     * @return true when empty.
     */
    [[nodiscard]] bool empty() const noexcept
    {
        return m_internal == nullptr;
    }

    /**
     * @brief Returns the current ref count.
     * @return sharing deleters, or 0 when empty.
     */
    [[nodiscard]] int use_count() const noexcept
    {
        return (m_internal != nullptr) ? m_internal->m_ref_count : 0;
    }

private:
    DeleterInternal* m_internal;
};

} // namespace io::buffering

export module io_buffering:deleter_internal;

import std;

export namespace io::buffering {

class DeleterInternal
{
public:
    int m_ref_count{1};
    /** @brief Runs the wrapped action; each concrete type plugs in its callable. */
    virtual void destroy() noexcept = 0;
    /** @brief Default ctor; the ref count starts at 1. */
    virtual ~DeleterInternal() = default;

    /** @brief Default ctor — ref count starts at 1 via the member initializer above. */
    DeleterInternal() = default;
    /** @brief Deleted; copying this base would slice. */
    DeleterInternal(const DeleterInternal&) = delete;
    /** @brief Deleted; same slicing reason as the copy ctor. */
    DeleterInternal& operator=(const DeleterInternal&) = delete;
    /** @brief Deleted; same slicing reason as the copy ctor. */
    DeleterInternal(DeleterInternal&&) = delete;
    /** @brief Deleted; same slicing reason as the copy ctor. */
    DeleterInternal& operator=(DeleterInternal&&) = delete;
};
} // namespace io::buffering

export module shared:handler_interface;

import std;

export namespace shared {

class HandlerInterface
{
public:
    /** @brief Virtual dtor; polymorphic controllers clean up through the base pointer. */
    virtual ~HandlerInterface() = default;
    HandlerInterface() = default;
    HandlerInterface(const HandlerInterface&) = delete;
    HandlerInterface& operator=(const HandlerInterface&) = delete;
    HandlerInterface(HandlerInterface&&) = delete;
    HandlerInterface& operator=(HandlerInterface&&) = delete;

    /**
     * @brief Puts the handler identified by `identifier` on the run queue.
     * @param identifier the handler's id.
     */
    virtual void schedule(std::uint32_t identifier) = 0;
    /**
     * @brief Pulls the handler off the run queue, parked but not killed.
     * @param identifier the handler's id to deschedule.
     */
    virtual void deschedule(std::uint32_t identifier) = 0;
    /**
     * @brief Tears the handler down for good; a release is final.
     * @param identifier the handler's id to release.
     */
    virtual void release(std::uint32_t identifier) = 0;
};

} // namespace shared

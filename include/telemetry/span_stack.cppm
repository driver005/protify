export module telemetry:span_stack;

import std;
import interfaces;

export namespace telemetry {

/** @brief Per-thread ambient span stacks owned by one Telemetry service. */
class SpanStack
{
public:
    /** @brief Pushes `context` onto the calling thread's stack. */
    void push(const interfaces::SpanContext& context)
    {
        const auto THREAD = std::this_thread::get_id();
        std::scoped_lock lock(m_mutex);
        m_stacks[THREAD].push_back(context);
    }

    /** @brief Returns the calling thread's current ambient context, if any. */
    [[nodiscard]] std::optional<interfaces::SpanContext> current() const
    {
        const auto THREAD = std::this_thread::get_id();
        std::scoped_lock lock(m_mutex);
        const auto found = m_stacks.find(THREAD);
        if (found == m_stacks.end() || found->second.empty()) {
            return std::nullopt;
        }
        return found->second.back();
    }

    /** @brief Removes the matching span id from the calling thread's stack. */
    void pop(const std::array<std::byte, 8>& span_id)
    {
        const auto THREAD = std::this_thread::get_id();
        std::scoped_lock lock(m_mutex);
        const auto found = m_stacks.find(THREAD);
        if (found == m_stacks.end()) {
            return;
        }
        auto& stack = found->second;
        std::erase_if(
            stack,
            [&span_id](const interfaces::SpanContext& context)
            {
                return context.span_id == span_id;
            }
        );
        if (stack.empty()) {
            m_stacks.erase(found);
        }
    }

private:
    mutable std::mutex m_mutex;
    std::unordered_map<std::thread::id, std::vector<interfaces::SpanContext>> m_stacks;
};

} // namespace telemetry

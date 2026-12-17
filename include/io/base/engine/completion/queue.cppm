export module io_base_engine:completion_queue;

import std;
import :types;

export namespace io::base::engine {

/** @brief Thread-safe hand-off queue between completion callbacks and the reactor loop. */
class CompletionQueue
{
public:
    CompletionQueue() = default;

    CompletionQueue(const CompletionQueue&) = delete;
    CompletionQueue& operator=(const CompletionQueue&) = delete;
    CompletionQueue(CompletionQueue&&) = delete;
    CompletionQueue& operator=(CompletionQueue&&) = delete;

    ~CompletionQueue() = default;

    /**
     * @brief Pushes a completion under the mutex.
     * @param completion completion to enqueue.
     */
    void push(IoCompletion completion)
    {
        std::scoped_lock lock{m_mutex};
        m_completions.push_back(completion);
    }

    /**
     * @brief Pops the oldest completion if one exists.
     * @return the completion, or nullopt.
     */
    [[nodiscard]] std::optional<IoCompletion> try_pop()
    {
        std::scoped_lock lock{m_mutex};
        if (m_completions.empty()) {
            return std::nullopt;
        }
        IoCompletion completion = m_completions.front();
        m_completions.pop_front();
        return completion;
    }

    /** @brief Reports whether the queue is empty, under the mutex. */
    [[nodiscard]] bool empty() const
    {
        std::scoped_lock lock{m_mutex};
        return m_completions.empty();
    }

    /** @brief Returns the queued completion count, under the mutex. */
    [[nodiscard]] std::size_t size() const
    {
        std::scoped_lock lock{m_mutex};
        return m_completions.size();
    }

private:
    mutable std::mutex m_mutex{};
    std::deque<IoCompletion> m_completions{};
};

} // namespace io::base::engine

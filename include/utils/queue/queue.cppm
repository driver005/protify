export module utils_queue;

export import :consts;
export import :node;
export import :atomic_list;
export import :page;
export import :pager;

import std;

/** @brief One producer's slot: an id plus its private pager. */
export template<typename T>
struct ThreadNode : Node
{
    ThreadNode(std::size_t slot, AtomicList* recycle_list) :
        Node{},
        m_slot_id{slot},
        m_pager{new Pager<T>{recycle_list}}
    {
    }

    ~ThreadNode()
    {
        delete m_pager;
    }

    std::size_t m_slot_id{0};
    Pager<T>* m_pager{nullptr};
};

/** @brief Multi-producer queue front-end over per-thread pagers. */
export template<typename T>
class ConcurrentQueue
{
public:
    ConcurrentQueue(AtomicList* queue_list, AtomicList* recycle_list) :
        m_queue_list{queue_list},
        m_recycle_list{recycle_list}
    {
    }

    /** @brief Enqueues one item on this producer's pager. */
    bool enqueue(const ThreadNode<T>& node, const T& item)
    {
        return node.m_pager->template enqueue<AllocationMode::CAN_ALLOC>(item);
    }

    /** @brief Enqueues `count` items on this producer's pager. */
    bool enqueue_bulk(const ThreadNode<T>& node, const T* items, std::size_t count)
    {
        return node.m_pager->template enqueue_bulk<AllocationMode::CAN_ALLOC>(items, count);
    }

    /** @brief Enqueues without allocating a new page. */
    bool try_enqueue(const ThreadNode<T>& node, const T& item)
    {
        return node.m_pager->template enqueue<AllocationMode::CANNOT_ALLOC>(item);
    }

    /** @brief Enqueues a bulk without allocating a new page. */
    bool try_enqueue_bulk(const ThreadNode<T>& node, const T* items, std::size_t count)
    {
        return node.m_pager->template enqueue_bulk<AllocationMode::CANNOT_ALLOC>(items, count);
    }

    /** @brief Pops one item from the first pager that has data. */
    bool try_dequeue(T& item)
    {
        for (auto* raw = m_queue_list->get_head(); raw != nullptr;
             raw = raw->m_next.load(std::memory_order_acquire)) {
            auto* node = static_cast<ThreadNode<T>*>(raw);
            if (node->m_pager->template dequeue<AllocationMode::CAN_ALLOC>(item)) {
                return true;
            }
        }
        return false;
    }

    /** @brief Pops up to `max` items from one or more pagers. */
    std::size_t try_dequeue_bulk(T* items, std::size_t max)
    {
        std::size_t count = 0;

        while (count < max) {
            bool found = false;

            for (auto* raw = m_queue_list->get_head(); raw != nullptr;
                 raw = raw->m_next.load(std::memory_order_acquire)) {
                auto* node = static_cast<ThreadNode<T>*>(raw);
                if (node->m_pager->template dequeue<AllocationMode::CAN_ALLOC>(items[count])) {
                    ++count;
                    found = true;
                    break;
                }
            }

            if (!found) {
                break;
            }
        }

        return count;
    }

    /** @brief Approximate number of queued items across all pagers. */
    [[nodiscard]] std::size_t size_approx() const noexcept
    {
        std::size_t count = 0;

        for (auto* raw = m_queue_list->get_head(); raw != nullptr;
             raw = raw->m_next.load(std::memory_order_acquire)) {
            auto* node = static_cast<ThreadNode<T>*>(raw);
            count += node->m_pager->size();
        }

        return count;
    }

    /** @brief Registers the calling thread and returns its slot. */
    ThreadNode<T>* register_thread()
    {
        auto* node = new ThreadNode<T>{thread_slot(), m_recycle_list};
        m_queue_list->add(node);
        return node;
    }

    /** @brief Spawns a producer that loops until stopped. */
    void add_producer(std::function<void(ThreadNode<T>&)> work)
    {
        std::scoped_lock lock{m_threads_mu};

        m_producers.emplace_back(
            [this, callback = std::move(work)](const std::stop_token& stop_token)
            {
                auto* node = register_thread();
                while (!stop_token.stop_requested()) {
                    callback(*node);
                }
            }
        );
    }

    /** @brief Spawns a consumer that loops until stopped. */
    void add_consumer(std::function<void()> work)
    {
        std::scoped_lock lock{m_threads_mu};

        m_consumers.emplace_back(
            [callback = std::move(work)](const std::stop_token& stop_token)
            {
                while (!stop_token.stop_requested()) {
                    callback();
                }
            }
        );
    }

    /** @brief Requests stop on every spawned thread. */
    void stop_all()
    {
        std::scoped_lock lock{m_threads_mu};

        for (auto& producer: m_producers) {
            producer.request_stop();
        }
        for (auto& consumer: m_consumers) {
            consumer.request_stop();
        }
    }

private:
    /** @brief Hashes the current thread id into a slot number. */
    [[nodiscard]] std::size_t thread_slot() const
    {
        return std::hash<std::thread::id>{}(std::this_thread::get_id());
    }

    AtomicList* m_queue_list{nullptr};
    AtomicList* m_recycle_list{nullptr};

    std::mutex m_threads_mu;
    std::vector<std::jthread> m_producers;
    std::vector<std::jthread> m_consumers;
};

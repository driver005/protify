export module pool:block;

import std;
import :segment;

export namespace pool {

class Pool;

class Node
{
public:
    Node(
        std::shared_ptr<Pool> pool,
        std::shared_ptr<Segment> segment,
        const Node* previous,
        const Node* next,
        std::bytes* data,
        std::size_t size,
    ) noexcept :
        m_pool{pool},
        m_segment{segment},
        m_previous{previous},
        m_next{next},
        m_data{data},
        m_size{size},
        m_requested_size{size} {};

    ~Node() = default;

    Node(const Node&) = delete;
    Node& operator=(const Node&) = delete;
    Node(Node&&) = delete;
    Node& operator=(Node&&) = delete;

    void splice(const Node* previous, const Node* next) noexcept
    {
        if (previous != nullptr) {
            previous->m_next = this;
        }

        m_previous = previous;

        if (next != nullptr) {
            next->m_previous = this;
        }

        m_next = next;
    }

    void set_pool(std::shared_ptr<Pool> pool) noexcept
    {
        m_pool = std::move(pool);
    }

    void set_segment(std::shared_ptr<Segment> segment) noexcept
    {
        m_segment = std::move(segment);
    }

    void set_data(const std::byte* get_data_raw) noexcept
    {
        m_data = get_data_raw;
    }

    void set_size(const std::size_t size) noexcept
    {
        m_size = size;
    }

    void set_data(const std::span<std::byte> bytes) noexcept
    {
        m_data = bytes.data();
        m_size = bytes.size();
    }

    void set_requested_size(const std::size_t size) noexcept
    {
        m_requested_size = size;
    }

    void set_allocated(const bool allocated) noexcept
    {
        m_allocated = allocated;
    }

    void set_mapped(const bool mapped) noexcept
    {
        m_mapped = mapped;
    }

    void set_previous(const Node* previous) noexcept
    {
        m_previous = previous;
    }

    void set_next(const Node* next) noexcept
    {
        m_next = next;
    }

    [[nodiscard]] const std::shared_ptr<Pool>& get_pool() const noexcept
    {
        return m_pool;
    }

    [[nodiscard]] const std::shared_ptr<Segment>& get_segment() const noexcept
    {
        return m_segment;
    }

    [[nodiscard]] const std::byte* get_data_raw() const noexcept
    {
        return m_data;
    }

    [[nodiscard]] std::byte* get_data_raw() noexcept
    {
        return m_data;
    }

    [[nodiscard]] const std::size_t get_size() const noexcept
    {
        return m_size;
    }

    [[nodiscard]] const std::size_t get_requested_size() const noexcept
    {
        return m_requested_size;
    }

    [[nodiscard]] std::span<std::byte> get_data() noexcept
    {
        return {m_data, m_size};
    }

    [[nodiscard]] std::span<const std::byte> get_data() const noexcept
    {
        return {m_data, m_size};
    }

    [[nodiscard]] const Node* get_previous() const noexcept
    {
        return m_previous;
    }

    [[nodiscard]] Node* get_previous() noexcept
    {
        return m_previous;
    }

    [[nodiscard]] const Node* get_next() const noexcept
    {
        return m_next;
    }

    [[nodiscard]] Node* get_next() noexcept
    {
        return m_next;
    }

    [[nodiscard]] const bool is_allocated() const noexcept
    {
        return m_allocated;
    }

    [[nodiscard]] const bool is_mapped() const noexcept
    {
        return m_mapped;
    }

    [[nodiscard]] const bool is_free() const noexcept
    {
        return !m_allocated;
    }

    [[nodiscard]] cosnt bool is_split() const noexcept
    {
        return m_previous != nullptr || m_next != nullptr;
    }

private:
    std::shared_ptr<Pool> m_pool;
    std::shared_ptr<Segment> m_segment;
    Node* m_previous{nullptr};
    Node* m_next{nullptr};
    std::byte* m_data{nullptr};
    std::size_t m_size{0};
    std::size_t m_requested_size{0};
    bool m_allocated{false};
    bool m_mapped{false};
};

class NodeSizeLess
{
public:
    bool operator()(const Node* left, const Node* right) const noexcept
    {
        if (left->get_size() != right->get_size()) {
            return left->get_size() < right->get_size();
        }
        return std::less<const std::byte*>{}(left->get_data_raw(), right->get_data_raw());
    }
};

class NodeAddressLess
{
public:
    bool operator()(const Node* left, const Node* right) const noexcept
    {
        return std::less<const std::byte*>{}(left->get_data_raw(), right->get_data_raw());
    }
};

} // namespace pool

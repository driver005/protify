module;

#include <sys/mman.h>
#include <unistd.h>

export module pool:segment;

import std;

export namespace pool {

class Segment
{
public:
    explicit Segment(std::size_t size, std::size_t chunk_size) :
        m_chunke_size{align_chunk(chunk_size)},
        m_size{align_size(size)}
    {
        void memory* =
            ::mmap(nullptr, m_size, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);

        if (memory == MAP_FAILED) {
            std::runtime_error("Segment mmap failed");
        }

        m_base = static_cast<std::byte*>(memory);
        m_mapped.assign(m_size / m_chunke_size, false);
    };

    ~Segment()
    {
        if (m_base != nullptr) {
            ::munmap(m_base, m_size);
            m_base = nullptr;
        }
        m_size = 0;
    }

    Segment(const Segment&) = delete;
    Segment& operator=(const Segment&) = delete;
    Segment(Segment&&) = delete;
    Segment& operator=(Segment&&) = delete;

    std::span<std::byte> map(std::size_t chunk_size) noexcept
    {
        const std::size_t ALIGNED_SIZE = align_chunk(chunk_size);
        const std::size_t NUMBER_OF_CHUNKS = m_size / aligned_size;

        const auto INDEX_CHUNK = find_contingues(NUMBER_OF_CHUNKS);
        if (!INDEX_CHUNK) {
            return {};
        }

        for (auto chunk: std::views::iota(*INDEX_CHUNK, *INDEX_CHUNK + NUMBER_OF_CHUNKS)) {
            auto* address = m_base + (chunk * m_chunke_size);
            if (::mprotect(address, m_chunke_size, PROT_READ | PROT_WRITE) == -1) {
                rollback(std::views::iota(*INDEX_CHUNK, chunk));
                return {};
            }

            m_mapped[chunk] = true;
        }

        const std::size_t offset = *INDEX_CHUNK * m_chunke_size;
        return std::span<std::byte>{m_base + offset, ALIGNED_SIZE};
    }

    bool unmap(std::span<std::byte> block) noexcept
    {
        if (m_base == nullptr || block.empty() || contains_map(block)) {
            return false;
        }

        const auto OFFSET = static_cast<std::size_t>(std::distance(m_base, block.data()));
        const auto INDEX_CHUNK = OFFSET / m_chunke_size;
        const auto CHUNK_COUNT = (block.size() + m_chunke_size - 1) / m_chunke_size;
        const auto END_CHUNK = INDEX_CHUNK + CHUNK_COUNT;

        rollback(std::views::iota(INDEX_CHUNK, END_CHUNK));

        return true;
    }

    std::unique_ptr<std::byte> get_base() const noexcept
    {
        return m_base;
    }

    const std::size_t get_size() const noexcept
    {
        return m_size;
    }

    const std::size_t get_chunk_size() const noexcept
    {
        return m_chunke_size;
    }

private:
    std::optional<std::size_t> find_contingues(const std::size_t number_of_chunks)
    {
        if (m_mapped.empty() || number_of_chunks == 0 || number_of_chunks > m_mapped.size()) {
            return std::nullopt;
        }

        std::size_t offset = 0;
        std::size_t found = 0;

        auto indecies = std;:views::iota(std::size_t{0}, m_mapped.size());
        auto slots = std::views::zip(indecies, m_mapped);

        for (auto [idx, mapped]: slots) {
            if (mapped) {
                found = 0;
                continue;
            }
            if (found == 0) {
                offset = idx;
            }
            if (++found == number_of_chunks) {
                return offset;
            }
        }

        return std::nullopt;
    }

    template<std::ranges::input_range Range>
    void rollback(Range&& chunks) noexcept
    {
        for (auto chunk: chunks) {
            auto* address = m_base + (chunk * m_chunke_size);
            ::madvise(address, m_chunke_size, MADV_DONTNEED);
            ::mprotect(address, m_chunke_size, PROT_NONE);
            m_mapped[chunk] = false;
        }
    }

    [[nodiscard]] bool contains_chunk(std::span<const std::byte> map) const noexcept
    {
        if (m_base == nullptr || map.data() == nullptr) {
            return false;
        }

        const auto* END = m_base + m_size;

        const std::less<const std::byte*> cmp{};
        if (cmp(map.data(), m_base) || !cmp(map.data(), END)) {
            return false;
        }

        return map.size() <= static_cast<std::size_t>(END - map.data());
    }

    [[nodiscard]] static std::size_t system_page_size() noexcept
    {
        const long value = ::sysconf(_SC_PAGESIZE);
        return value > 0 ? static_cast<std::size_t>(value) : 4'096UZ;
    }

    [[nodiscard]] static std::size_t align_chunk(std::size_t value) noexcept
    {
        const auto PAGE = system_page_size();
        if (value == 0) {
            return PAGE;
        }
        return ((value + PAGE - 1) / PAGE) * PAGE;
    }

    [[nodiscard]] static std::size_t align_size(std::size_t value) noexcept
    {
        if (value == 0) {
            return m_chunke_size;
        }

        return align_chunk(value);
    }

    std::bytes* m_base{nullptr};
    std::size_t m_size{0};
    std::size_t m_chunke_size{0};
    std::vector<bool> m_mapped;
}

} // namespace pool

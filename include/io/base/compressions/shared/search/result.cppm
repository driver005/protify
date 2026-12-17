export module io_base_compressions:search_result;

import std;

export namespace io::shared_codec {

class SearchResult
{
public:
    static constexpr std::size_t NPOS = std::numeric_limits<std::size_t>::max();

    // Default constructor (initializes to NPOS)
    /** @brief Builds a not-found result, index `NPOS`. */
    constexpr SearchResult() noexcept :
        m_value(NPOS)
    {
    }

    // Main constructor to replace sr_make
    /**
     * @brief Packs an index and the match flags into one word.
     * @param idx table index this result points at.
     * @param is_static true when the entry lives in the static table.
     * @param is_full true for a full name+value match, false for name-only.
     */
    constexpr SearchResult(std::size_t idx, bool is_static = false, bool is_full = false) noexcept :
        m_value((is_static ? STATIC_BIT : 0) | (is_full ? FULL_BIT : 0) | (idx & INDEX_MASK))
    {
    }

    // Static helper for "Not Found"
    /** @brief Returns a not-found result. */
    static constexpr SearchResult none() noexcept
    {
        return {};
    }

    // Status checks
    /**
     * @brief Reports whether this result is a hit.
     * @return true unless the index is `NPOS`.
     */
    [[nodiscard]] constexpr bool found() const noexcept
    {
        return m_value != NPOS;
    }

    /**
     * @brief Reports the static-table flag.
     * @return true for a hit in the static table.
     */
    [[nodiscard]] constexpr bool is_static() const noexcept
    {
        return ((m_value & STATIC_BIT) != 0U) && m_value != NPOS;
    }

    /**
     * @brief Reports the full-match flag.
     * @return true for a full name+value match.
     */
    [[nodiscard]] constexpr bool is_full_match() const noexcept
    {
        return ((m_value & FULL_BIT) != 0U) && m_value != NPOS;
    }

    // Data retrieval
    /**
     * @brief Returns the packed table index with the flag bits masked off.
     * @warning No `found()` check; an unfound result yields `NPOS & INDEX_MASK`.
     * @return table index.
     */
    [[nodiscard]] constexpr std::size_t index() const noexcept
    {
        return m_value & INDEX_MASK;
    }

    // Optional: Implicit conversion to bool for easy "if (result)" checks
    /**
     * @brief Truthy when the lookup found something.
     * @return same as `found()`.
     */
    constexpr explicit operator bool() const noexcept
    {
        return found();
    }

private:
    static constexpr std::size_t STATIC_BIT = std::size_t{1} << ((sizeof(std::size_t) * 8) - 1);
    static constexpr std::size_t FULL_BIT = std::size_t{1} << ((sizeof(std::size_t) * 8) - 2);
    static constexpr std::size_t INDEX_MASK = ~(STATIC_BIT | FULL_BIT);

    std::size_t m_value;
};

} // namespace io::shared_codec

export module io_base_compressions:dynamic_table;

import std;
import hashmap;
import interfaces;
import :shared_types;
import :shared_consts;


import :header_key;
import :header_key_type;
import :qpack_map;
import :static_table;
export namespace io::shared_codec::table {

class DynamicTable
{
public:
    /**
     * @brief Builds an empty table with a byte budget.
     * @param max_size eviction budget in bytes, 4096 by default.
     */
    explicit DynamicTable(std::size_t max_size = 4'096) :
        m_max_size{max_size}
    {
        // TODO: add reserve support to our map and set an initial capacity based on max_size
        // and average entry size m_map.reserve(128); // Initial capacity to reduce early
        // collisions
    }

    /**
     * @brief Inserts a raw name/value pair.
     * @tparam Calc index scheme, HPACK or QPACK.
     * @param name header name.
     * @param value header value.
     * @return new generation (QPACK) or position (HPACK).
     */
    template<IndexCalculation Calc = IndexCalculation::Q_PACK>
    std::size_t insert(std::string_view name, std::string_view value)
    {
        auto field = std::make_shared<interfaces::io::HeaderField<false>>(name, value);
        return insert<Calc>(std::move(field));
    }

    /**
     * @brief Inserts a token/value pair.
     * @tparam Calc index scheme, HPACK or QPACK.
     * @param token header token.
     * @param value header value.
     * @return new generation (QPACK) or position (HPACK).
     */
    template<IndexCalculation Calc = IndexCalculation::Q_PACK>
    std::size_t insert(interfaces::io::types::Token token, std::string_view value)
    {
        auto field = std::make_shared<interfaces::io::HeaderField<true>>(token, value);
        return insert<Calc>(std::move(field));
    }

    /**
     * @brief Inserts a built field, evicting oldest entries to make room.
     * @warning A field bigger than the whole budget wipes the table and returns 0.
     * @tparam Calc QPACK uses generations, HPACK uses live positions.
     * @tparam IsStatic whether the field targets the static or dynamic table.
     * @param field field to insert; ownership moves in.
     * @return new generation or position, or 0 when it was evicted instead.
     */
    template<IndexCalculation Calc = IndexCalculation::Q_PACK, bool IsStatic>
    std::size_t insert(std::shared_ptr<interfaces::io::HeaderField<IsStatic>> field)
    {
        // Entry alone blows the whole budget — wipe the table instead of trying to make room,
        // and report it as a non-insert.
        const std::size_t ENTRY_SIZE = field->size();
        if (ENTRY_SIZE > m_max_size) {
            evict_all();
            return 0;
        }

        // Evict oldest-first until there's room for the new entry.
        while (!m_deque.empty() && m_current_size + ENTRY_SIZE > m_max_size) {
            evict_oldest();
        }

        // Generation is monotonic and never reused, even across evictions — that's what makes
        // QPACK's absolute indexing scheme work.
        ++m_generation;
        m_current_size += ENTRY_SIZE;

        // Same double-index motion as the static table: full match key plus name-only key,
        // both pointing at this generation.
        m_map.upsert(
            HeaderKey{field->get_name(), field->get_value(), HeaderKeyType::FULL_MATCH},
            m_generation
        );
        m_map.upsert(HeaderKey{field->get_name(), "", HeaderKeyType::NAME_ONLY}, m_generation);

        m_deque.push_front(std::move(field));

        // QPACK callers want the raw generation; HPACK callers want it converted to a live
        // relative position.
        if constexpr (Calc == IndexCalculation::Q_PACK) {
            return m_generation;
        } else {
            return generation_to_position(m_generation);
        }
    }

    /**
     * @brief Searches live entries, full match first, then name-only.
     * @tparam Calc index scheme, HPACK or QPACK.
     * @param name header name to find.
     * @param value header value to find.
     * @return a found result, or `SearchResult::none()`.
     */
    template<IndexCalculation Calc = IndexCalculation::Q_PACK>
    [[nodiscard]] SearchResult search(std::string_view name, std::string_view value) const noexcept
    {
        // Same full-match-then-name-only fallback pattern as StaticTable::search().
        if (auto result = search_full_match<Calc>(name, value); result.found()) {
            return result;
        }

        if (auto result = search_name_only<Calc>(name); result.found()) {
            return result;
        }

        return SearchResult::none();
    }

    /**
     * @brief Searches live entries for an exact name+value match.
     * @tparam Calc QPACK returns the generation, HPACK the live position.
     * @param name header name to find.
     * @param value header value to find.
     * @return a found result, or `SearchResult::none()`.
     */
    template<IndexCalculation Calc = IndexCalculation::Q_PACK>
    [[nodiscard]] SearchResult
    search_full_match(std::string_view name, std::string_view value) const noexcept
    {
        // Map stores raw generations — QPACK wants that as-is, HPACK needs it converted to a
        // live relative position first.
        if (auto generation = m_map.find(name, value, HeaderKeyType::FULL_MATCH)) {
            if constexpr (Calc == IndexCalculation::Q_PACK) {
                return SearchResult{*generation, false, true};
            } else {
                return SearchResult{generation_to_position(*generation), false, true};
            }
        }

        return SearchResult::none();
    }

    /**
     * @brief Searches live entries by name only.
     * @tparam Calc index scheme, HPACK or QPACK.
     * @param name header name to find.
     * @return a found result, or `SearchResult::none()`.
     */
    template<IndexCalculation Calc = IndexCalculation::Q_PACK>
    [[nodiscard]] SearchResult search_name_only(std::string_view name) const noexcept
    {
        // Same QPACK-vs-HPACK conversion split as search_full_match() above.
        if (auto generation = m_map.find(name, "", HeaderKeyType::NAME_ONLY)) {
            if constexpr (Calc == IndexCalculation::Q_PACK) {
                return SearchResult{*generation, false, false};
            } else {
                return SearchResult{generation_to_position(*generation), false, false};
            }
        }

        return SearchResult::none();
    }

    /**
     * @brief Looks up an entry by relative position.
     * @param pos position counted back from the newest entry.
     * @return the entry, or `std::nullopt` when out of range.
     */
    [[nodiscard]] std::optional<interfaces::io::HeaderEntry>
    at_positon(std::size_t pos) const noexcept
    {
        return (pos < m_deque.size())
                   ? std::optional{m_deque[pos]}
                   : std::nullopt; // FIXME(clang-tidy): unchecked operator[], consider .at()
    }

    /**
     * @brief Looks up an entry by QPACK generation.
     * @param gen generation to look up.
     * @return the entry, or `std::nullopt` when evicted or never issued.
     */
    [[nodiscard]] std::optional<interfaces::io::HeaderEntry>
    at_generation(std::size_t gen) const noexcept
    {
        const std::size_t POS = generation_to_position(gen);
        return (POS != SearchResult::NPOS)
                   ? std::optional{m_deque[POS]}
                   : std::nullopt; // FIXME(clang-tidy): unchecked operator[], consider .at()
    }

    /**
     * @brief Maps a generation to a live position.
     * @param gen generation to convert.
     * @return the position, or `NPOS` when evicted or never issued.
     */
    [[nodiscard]] std::size_t generation_to_position(std::size_t gen) const noexcept
    {
        // Generation 0 was never issued, and anything past the current counter or with an
        // empty table can't possibly be live.
        if (gen == 0 || gen > m_generation || m_deque.empty()) {
            return SearchResult::NPOS;
        }
        // Work out the oldest generation still tracked in the deque — anything older than that
        // has already been evicted.
        const std::size_t OLDEST = m_generation - (m_deque.size() - 1);
        if (gen < OLDEST) {
            return SearchResult::NPOS;
        }
        // Newest entry is position 0, so distance from the current generation is the position.
        return m_generation - gen;
    }

    /**
     * @brief Sets the byte budget, evicting at once if it shrank.
     * @param new_max new budget.
     */
    void set_max_size(std::size_t new_max)
    {
        m_max_size = new_max;
        // Shrinking below current usage means evicting oldest-first until it fits again;
        // growing is a no-op since the loop condition's already false.
        while (!m_deque.empty() && m_current_size > m_max_size) {
            evict_oldest();
        }
    }

    /**
     * @brief Returns the live entry count.
     * @return entry count.
     */
    [[nodiscard]] std::size_t get_size() const noexcept
    {
        return m_deque.size();
    }

    /**
     * @brief Returns the bytes currently used.
     * @return usage per RFC 7541 accounting.
     */
    [[nodiscard]] std::size_t get_current_size() const noexcept
    {
        return m_current_size;
    }

    /**
     * @brief Returns total inserts, evicted ones included.
     * @return generation counter.
     */
    [[nodiscard]] std::size_t get_insert_count() const noexcept
    {
        return m_generation;
    }

    /**
     * @brief Returns the byte budget.
     * @return max size in bytes.
     */
    [[nodiscard]] std::size_t get_max_size() const noexcept
    {
        return m_max_size;
    }

private:
    /** @brief Evicts the oldest entry and unwinds its bookkeeping. */
    void evict_oldest()
    {
        if (m_deque.empty()) {
            return;
        }
        // Deque's ordered newest-to-oldest (push_front on insert), so the tail is the eviction
        // target.
        const auto& field = m_deque.back();
        const std::size_t OLDEST_GEN = m_generation - (m_deque.size() - 1);

        // Materialize the name/value as owned strings — Token-backed fields need stringifying
        // first, string-backed ones just get copied.
        const auto [name, value] = std::visit(
            [](const auto& field) -> std::pair<std::string, std::string>
            {
                if constexpr (
                    std::is_same_v<
                        std::decay_t<decltype(field)>,
                        std::shared_ptr<interfaces::io::HeaderField<true>>>
                ) {
                    return {
                        std::string(
                            interfaces::io::types::TokenCodec::to_string(field->get_name())
                        ),
                        std::string(field->get_value())
                    };
                } else {
                    return {std::string(field->get_name()), std::string(field->get_value())};
                }
            },
            field
        );

        // FULL_MATCH entry always belonged solely to this generation — safe to erase outright.
        m_map.erase(name, value, HeaderKeyType::FULL_MATCH);
        // NAME_ONLY entry might've been reclaimed by a newer insert with the same name, so only
        // erase it if it still points at the generation being evicted.
        if (auto current_name_match = m_map.find(name, "", HeaderKeyType::NAME_ONLY)) {
            if (*current_name_match == OLDEST_GEN) {
                m_map.erase(name, "", HeaderKeyType::NAME_ONLY);
            }
        }
        m_current_size -= (name.size() + value.size() + ENTRY_OVERHEAD);
        m_deque.pop_back();
    }

    /** @brief Clears the whole table and resets the byte counter. */
    void evict_all()
    {
        m_map.clear();
        m_deque.clear();
        m_current_size = 0;
    }

    std::size_t m_max_size;
    std::size_t m_current_size = 0;
    std::size_t m_generation = 0;
    std::deque<interfaces::io::HeaderEntry> m_deque;
    QpackMap m_map;
};

} // namespace io::shared_codec::table

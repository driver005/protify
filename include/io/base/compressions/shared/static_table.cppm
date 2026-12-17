export module io_base_compressions:static_table;

import std;
import hashmap;
import interfaces;
import :shared_types;
import :shared_consts;


import :header_key;
import :header_key_type;
import :qpack_map;
export namespace io::shared_codec::table {

template<const auto& Table>
    requires StaticHeaderTable<decltype(Table)>
class StaticTable
{
public:
    static constexpr std::size_t STATIC_SIZE = std::size(Table);

    /**
     * @brief Looks up a static entry by index.
     * @param idx static-table index.
     * @return the entry, or `std::nullopt` when out of range.
     */
    [[nodiscard]] std::optional<std::shared_ptr<interfaces::io::HeaderField<true>>>
    at(std::size_t idx) const noexcept
    {
        if (idx >= STATIC_SIZE) {
            return std::nullopt;
        }
        // Returns the shared_ptr from the static array
        return Table[idx]; // FIXME(clang-tidy): unchecked operator[], consider .at();
                           // non-constant array index
    }

    /**
     * @brief Searches static entries, full match first, then name-only.
     * @tparam Calc index scheme, HPACK or QPACK.
     * @param name header name to find.
     * @param value header value to find.
     * @return a found result, or `SearchResult::none()`.
     */
    template<IndexCalculation Calc = IndexCalculation::Q_PACK>
    [[nodiscard]] SearchResult search(std::string_view name, std::string_view value) const noexcept
    {
        // Try the tighter full name+value match first, only fall back to name-only if that
        // whiffs.
        if (auto result = search_full_match<Calc>(name, value); result.found()) {
            return result;
        }

        if (auto result = search_name_only<Calc>(name); result.found()) {
            return result;
        }

        return SearchResult::none();
    }

    /**
     * @brief Searches static entries for an exact name+value match.
     * @tparam Calc index scheme, HPACK or QPACK.
     * @param name header name to find.
     * @param value header value to find.
     * @return a found result, or `SearchResult::none()`.
     */
    template<IndexCalculation Calc = IndexCalculation::Q_PACK>
    [[nodiscard]] SearchResult search_full_match(std::string_view name, std::string_view value) const noexcept
    {
        // HPACK indices are 1-based, QPACK 0-based — that +1 is the whole difference.
        if (auto positon = get_map().find(name, value, HeaderKeyType::FULL_MATCH)) {
            return SearchResult{*positon + (Calc == IndexCalculation::H_PACK), true, true};
        }

        return SearchResult::none();
    }

    /**
     * @brief Searches static entries by name only.
     * @tparam Calc index scheme, HPACK or QPACK.
     * @param name header name to find.
     * @return a found result, or `SearchResult::none()`.
     */
    template<IndexCalculation Calc = IndexCalculation::Q_PACK>
    [[nodiscard]] SearchResult search_name_only(std::string_view name) const noexcept
    {
        // Empty value passed to find() since NAME_ONLY entries never look at it anyway.
        if (auto positon = get_map().find(name, "", HeaderKeyType::NAME_ONLY)) {
            return SearchResult{*positon + (Calc == IndexCalculation::H_PACK), true, false};
        }

        return SearchResult::none();
    }

    /**
     * @brief Returns the fixed static entry count.
     * @return `STATIC_SIZE`.
     */
    static constexpr std::size_t size() noexcept
    {
        return STATIC_SIZE;
    }

private:
    /**
     * @brief Returns the static header map, built on first use.
     * @note Building can throw, so it is deferred past static initialization.
     */
    [[nodiscard]] const QpackMap& get_map() const noexcept
    {
        static const QpackMap MAP = []
        {
            QpackMap built;

            // TODO: We can optimize by adding reserve support to out our map
            // m.reserve(STATIC_SIZE * 2);

            // Every static-table entry gets indexed twice — once under a full name+value key
            // for exact matches, once under a name-only key for the fallback lookup.
            for (std::size_t i = 0; i < STATIC_SIZE; ++i) {
                const auto& field = Table[i]; // FIXME(clang-tidy): unchecked operator[],
                                              // consider .at(); non-constant array index

                built.upsert(
                    HeaderKey{field->get_name(), field->get_value(), HeaderKeyType::FULL_MATCH},
                    i
                );
                built.upsert(HeaderKey{field->get_name(), "", HeaderKeyType::NAME_ONLY}, i);
            }
            return built;
        }();
        return MAP;
    }
};

} // namespace io::shared_codec::table

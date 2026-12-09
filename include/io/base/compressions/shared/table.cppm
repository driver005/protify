export module io_base_compressions:shared_table;

import std;
import hashmap;
import interfaces;
import :shared_types;
import :shared_consts;

namespace io::shared_codec::table {

template<typename... Ts>
class Overloaded : public Ts...
{
public:
    using Ts::operator()...;
};

enum class HeaderKeyType : bool
{
    NAME_ONLY = false,
    FULL_MATCH = true
};

class HeaderKey
{
public:
    /**
     * @brief Builds a key from a raw header name.
     * @param name header name; borrowed, so it must outlive the key.
     * @param value header value, used only for `FULL_MATCH`.
     * @param type match mode; `NAME_ONLY` ignores `value`.
     * @throws std::runtime_error if `name` is empty.
     */
    HeaderKey(
        std::string_view name,
        std::string_view value = {},
        HeaderKeyType type = HeaderKeyType::NAME_ONLY
    ) :
        m_name(name),
        m_value(value),
        m_type(type)
    {
        // Guard clause — an empty string-name key is never valid, straight throw.
        if (std::holds_alternative<std::string_view>(m_name) &&
            std::get<std::string_view>(m_name).empty()) {
            throw std::runtime_error("Header name cannot be empty");
        }
    }

    /**
     * @brief Builds a key from a well-known header token.
     * @param token interned header token.
     * @param value header value, used only for `FULL_MATCH`.
     * @param type match mode; `NAME_ONLY` ignores `value`.
     */
    HeaderKey(
        interfaces::io::types::Token token,
        std::string_view value = {},
        HeaderKeyType type = HeaderKeyType::NAME_ONLY
    ) :
        m_name(token),
        m_value(value),
        m_type(type)
    {
    }

    /**
     * @brief Compares keys for full equality.
     * @param other key to compare against.
     * @return true when both describe the same entry.
     */
    // Compares m_name via std::get_if instead of std::variant::operator== — libstdc++'s
    // variant::operator== goes through std::get<>() internally, which carries an unconditional
    // (defensive, unreachable-here) valueless_by_exception() check that throws; std::get_if has
    // no throwing path at all, so dispatching manually on index() + get_if sidesteps the escape
    // entirely instead of just asserting it away.
    bool operator==(const HeaderKey& other) const noexcept
    {
        if (m_name.index() != other.m_name.index()) {
            return false;
        }

        bool name_equal = false;
        if (const auto* lhs = std::get_if<interfaces::io::types::Token>(&m_name)) {
            name_equal = (*lhs == *std::get_if<interfaces::io::types::Token>(&other.m_name));
        } else if (const auto* lhs_view = std::get_if<std::string_view>(&m_name)) {
            name_equal = (*lhs_view == *std::get_if<std::string_view>(&other.m_name));
        }

        return name_equal && m_type == other.m_type &&
               (m_type == HeaderKeyType::NAME_ONLY || m_value == other.m_value);
    }

    /**
     * @brief Compares against a raw name/value/type triple, allocation-free.
     * @param name header name to compare.
     * @param value header value, checked only for `FULL_MATCH`.
     * @param type must match this key's type.
     * @return true when the triple matches.
     */
    // Dispatches on m_name via std::get_if rather than std::visit — libstdc++'s std::visit
    // lowers to a jump table with an unconditional (defensive, unreachable-here)
    // __throw_bad_variant_access fallback for the "no alternative matched" case; std::get_if
    // never throws, so manual index()-driven dispatch removes the throwing path outright.
    [[nodiscard]] bool
    is_equal(std::string_view name, std::string_view value, HeaderKeyType type) const noexcept
    {
        // Type mismatch is an instant false — no point comparing name/value at all.
        if (m_type != type) {
            return false;
        }

        // Dispatch on whichever variant alternative this key's name actually holds —
        // Token gets stringified for comparison, string_view compares directly.
        bool name_match = false;
        if (const auto* token = std::get_if<interfaces::io::types::Token>(&m_name)) {
            name_match = interfaces::io::types::TokenCodec::to_string(*token) == name;
        } else if (const auto* view = std::get_if<std::string_view>(&m_name)) {
            name_match = (*view == name);
        }

        if (!name_match) {
            return false;
        }
        // Name matched — for NAME_ONLY that's the whole answer, FULL_MATCH also needs the
        // value.
        return (m_type == HeaderKeyType::NAME_ONLY) || (m_value == value);
    }

    /**
     * @brief Compares against a token/value/type triple.
     * @param token header token to compare.
     * @param value header value, checked only for `FULL_MATCH`.
     * @param type must match this key's type.
     * @return true when the triple matches.
     */
    // Same std::get_if-based dispatch as the string_view overload of is_equal() above — see
    // that overload's comment for why this avoids std::visit's internal throwing fallback.
    [[nodiscard]] bool is_equal(
        interfaces::io::types::Token token,
        std::string_view value,
        HeaderKeyType type
    ) const noexcept
    {
        // Same shape as the string_view overload — type mismatch bails immediately.
        if (m_type != type) {
            return false;
        }

        // Token-keyed sibling of the dispatch above: Token compares directly, string_view gets
        // the token stringified for comparison.
        bool name_match = false;
        if (const auto* stored_token = std::get_if<interfaces::io::types::Token>(&m_name)) {
            name_match = (*stored_token == token);
        } else if (const auto* view = std::get_if<std::string_view>(&m_name)) {
            name_match = (*view == interfaces::io::types::TokenCodec::to_string(token));
        }

        if (!name_match) {
            return false;
        }

        return (m_type == HeaderKeyType::NAME_ONLY) || (m_value == value);
    }

    /**
     * @brief Returns the stored name variant.
     * @return a `Token` or a `string_view`.
     */
    [[nodiscard]] constexpr std::variant<interfaces::io::types::Token, std::string_view>
    get_name() const noexcept
    {
        return m_name;
    }

    /**
     * @brief Returns the stored value.
     * @return value; meaningful only for `FULL_MATCH`.
     */
    [[nodiscard]] constexpr std::string_view get_value() const noexcept
    {
        return m_value;
    }

    /**
     * @brief Returns the match mode.
     * @return this key's `HeaderKeyType`.
     */
    [[nodiscard]] constexpr HeaderKeyType get_type() const noexcept
    {
        return m_type;
    }

private:
    std::variant<interfaces::io::types::Token, std::string_view> m_name;
    std::string_view m_value;
    HeaderKeyType m_type;
};

class HeaderEqual
{
public:
    using is_transparent = void;

    /**
     * @brief Compares two keys via `operator==`.
     * @param lhs left key.
     * @param rhs right key.
     * @return true when equal.
     */
    bool operator()(const HeaderKey& lhs, const HeaderKey& rhs) const noexcept
    {
        return lhs == rhs;
    }

    /**
     * @brief Heterogeneous lookup against a raw name triple.
     * @param key stored key.
     * @param name raw name to compare.
     * @param value raw value to compare.
     * @param type match mode to compare.
     * @return true on a match.
     */
    bool operator()(
        const HeaderKey& key,
        std::string_view name,
        std::string_view value,
        HeaderKeyType type
    ) const noexcept
    {
        return key.is_equal(name, value, type);
    }

    /**
     * @brief Heterogeneous lookup against a raw token triple.
     * @param key stored key.
     * @param token raw token to compare.
     * @param value raw value to compare.
     * @param type match mode to compare.
     * @return true on a match.
     */
    bool operator()(
        const HeaderKey& key,
        interfaces::io::types::Token token,
        std::string_view value,
        HeaderKeyType type
    ) const noexcept
    {
        return key.is_equal(token, value, type);
    }
};

class HeaderHasher
{
public:
    using is_transparent = void;

    /**
     * @brief Hashes a key, dispatching on its name alternative.
     * @param key key to hash.
     * @return combined hash of name, type, and value.
     */
    // Same std::get_if-based dispatch rationale as HeaderKey::is_equal() above — avoids
    // std::visit's internal throwing fallback rather than just asserting it unreachable.
    std::size_t operator()(const HeaderKey& key) const noexcept
    {
        const auto NAME = key.get_name();
        if (const auto* token = std::get_if<interfaces::io::types::Token>(&NAME)) {
            return hash_impl(*token, key.get_value(), key.get_type());
        }
        return hash_impl(*std::get_if<std::string_view>(&NAME), key.get_value(), key.get_type());
    }

    /**
     * @brief Hashes a raw name triple; matches `HeaderKey`'s own hash.
     * @param name header name.
     * @param value header value.
     * @param type match mode.
     * @return combined hash.
     */
    std::size_t
    operator()(std::string_view name, std::string_view value, HeaderKeyType type) const noexcept
    {
        return hash_impl(name, value, type);
    }

    /**
     * @brief Hashes a raw token triple; matches the string overload's hash.
     * @param token header token.
     * @param value header value.
     * @param type match mode.
     * @return combined hash.
     */
    std::size_t operator()(
        interfaces::io::types::Token token,
        std::string_view value,
        HeaderKeyType type
    ) const noexcept
    {
        return hash_impl(token, value, type);
    }

private:
    // Helper: Combines bits using the Golden Ratio to prevent collisions
    /**
     * @brief Mixes `value` into `seed` with the golden-ratio constant.
     * @param seed running hash, updated in place.
     * @param value component hash to fold in.
     */
    static void hash_combine(std::size_t& seed, std::size_t value) noexcept
    {
        seed ^= value + 0x9E'37'79'B9 + (seed << 6) + (seed >> 2);
    }

    /**
     * @brief Hashes name, type, and value for `FULL_MATCH` keys.
     * @param name header name.
     * @param value header value.
     * @param type match mode.
     * @return combined hash.
     */
    static std::size_t
    hash_impl(std::string_view name, std::string_view value, HeaderKeyType type) noexcept
    {
        // Name always contributes; value only folds in for FULL_MATCH so NAME_ONLY keys don't
        // pay for a value hash they don't use. Well-known names are hashed through their Token
        // so a string-keyed lookup matches a Token-keyed table entry (and vice versa) — the
        // heterogeneous hash overloads must agree with the stored key's hash.
        std::size_t hash = 0;
        if (const auto TOKEN = interfaces::io::types::TokenCodec::lookup(name); TOKEN.has_value()) {
            hash = std::hash<std::uint32_t>{}(std::to_underlying(*TOKEN));
        } else {
            hash = std::hash<std::string_view>{}(name);
        }
        if (type == HeaderKeyType::FULL_MATCH) {
            hash_combine(hash, std::hash<std::string_view>{}(value));
        }
        // Fold the type in too, so a NAME_ONLY and FULL_MATCH key with the same name never
        // collide with each other.
        hash_combine(hash, static_cast<std::size_t>(type));
        return hash;
    }

    /**
     * @brief Hashes a token, type, and value for `FULL_MATCH` keys.
     * @param token header token.
     * @param value header value.
     * @param type match mode.
     * @return combined hash.
     */
    static std::size_t hash_impl(
        interfaces::io::types::Token token,
        std::string_view value,
        HeaderKeyType type
    ) noexcept
    {
        // Same shape as the string overload, just hashing the Token's underlying integer.
        std::size_t hash = std::hash<std::uint32_t>{}(std::to_underlying(token));
        if (type == HeaderKeyType::FULL_MATCH) {
            hash_combine(hash, std::hash<std::string_view>{}(value));
        }
        hash_combine(hash, static_cast<std::size_t>(type));
        return hash;
    }
};

template<typename T>
concept StaticHeaderTable = requires(T table) {
    { std::size(table) } -> std::convertible_to<std::size_t>;
    requires std::same_as<
        std::decay_t<decltype(table[0])>,
        std::shared_ptr<interfaces::io::HeaderField<true>>>;
};

using QpackMap = hashmap::swiss::SwissHashMap<HeaderKey, std::size_t, HeaderHasher, HeaderEqual>;

} // namespace io::shared_codec::table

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
    static std::optional<std::shared_ptr<interfaces::io::HeaderField<true>>>
    at(std::size_t idx) noexcept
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
    static SearchResult search(std::string_view name, std::string_view value) noexcept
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
    static SearchResult search_full_match(std::string_view name, std::string_view value) noexcept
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
    static SearchResult search_name_only(std::string_view name) noexcept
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
    static const QpackMap& get_map() noexcept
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

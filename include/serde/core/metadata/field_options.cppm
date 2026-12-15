module;

export module serde_core:metadata_field_options;

import std;
import :metadata_types;
import :metadata_wire;

export namespace serde {

/** @brief Structural storage for a database collation name. */
class FieldCollationName
{
public:
    static constexpr std::size_t capacity = 64;

    char m_data[capacity]{};
    std::size_t m_size{0};

    constexpr FieldCollationName() = default;

    constexpr FieldCollationName(std::string_view value) noexcept :
        m_size{value.size() <= capacity ? value.size() : capacity}
    {
        for (std::size_t i = 0; i < m_size; ++i) {
            m_data[i] = value[i];
        }
    }

    [[nodiscard]] constexpr bool empty() const noexcept
    {
        return m_size == 0;
    }

    [[nodiscard]] constexpr std::string_view view() const noexcept
    {
        return {m_data, m_size};
    }
};

/** @brief Database-column metadata and fluent mutators. */
class FieldOptionsDb
{
public:
    bool m_primary_key = false;
    bool m_unique = false;
    bool m_nullable = true;
    bool m_skip_insert = false;
    bool m_skip_update = false;
    const char* m_ref_table = nullptr;
    const char* m_ref_column = nullptr;
    Collation m_collation = Collation::binary;
    FieldCollationName m_collation_name{};

    /** @brief Returns a copy with `m_primary_key` enabled. */
    [[nodiscard]] constexpr FieldOptionsDb pk() const
    {
        auto opt = *this;
        opt.m_primary_key = true;
        return opt;
    }

    /** @brief Returns a copy with `m_nullable` disabled. */
    [[nodiscard]] constexpr FieldOptionsDb not_null() const
    {
        auto opt = *this;
        opt.m_nullable = false;
        return opt;
    }

    /** @brief Returns a copy with `m_skip_insert` enabled. */
    [[nodiscard]] constexpr FieldOptionsDb no_insert() const
    {
        auto opt = *this;
        opt.m_skip_insert = true;
        return opt;
    }

    /** @brief Returns a copy with `m_skip_update` enabled. */
    [[nodiscard]] constexpr FieldOptionsDb no_update() const
    {
        auto opt = *this;
        opt.m_skip_update = true;
        return opt;
    }

    /** @brief Returns a copy with a foreign-key reference attached. */
    [[nodiscard]] constexpr FieldOptionsDb
    references(const char* table_name, const char* column_name) const
    {
        auto opt = *this;
        opt.m_ref_table = table_name;
        opt.m_ref_column = column_name;
        return opt;
    }

    /** @brief Returns a copy with a collation and optional database name attached. */
    [[nodiscard]] constexpr FieldOptionsDb
    collation(Collation value, std::string_view name = {}) const
    {
        auto opt = *this;
        opt.m_collation = value;
        opt.m_collation_name = FieldCollationName{name};
        return opt;
    }
};

/** @brief Role a reflected field plays in a query builder. */
enum class QueryRole : std::uint8_t
{
    none,
    filter,
    limit,
    offset,
    order,
    ignore
};

/** @brief How sibling `filter` fields are combined by the query builder. */
enum class QueryJoin : std::uint8_t
{
    And,
    Or
};

/** @brief Structural carrier for a field's validation pattern. */
class FieldPattern
{
public:
    const char* m_data{nullptr};
    std::size_t m_size{0};

    constexpr FieldPattern() = default;

    constexpr FieldPattern(std::string_view value) noexcept :
        m_data{value.data()},
        m_size{value.size()}
    {
    }

    [[nodiscard]] constexpr bool empty() const noexcept
    {
        return m_size == 0;
    }

    [[nodiscard]] constexpr std::string_view view() const noexcept
    {
        return m_data != nullptr ? std::string_view{m_data, m_size} : std::string_view{};
    }

    [[nodiscard]] constexpr operator std::string_view() const noexcept
    {
        return view();
    }
};

/** @brief Per-field wire, validation, query, cache, and database options. */
class FieldOptions
{
public:
    FieldOptionsDb m_db{};

    /// @brief Wire-key override; empty means fall back to `FieldDesc::name`.
    FieldWireName m_wire_name{};

    /// @brief Bitmask of WireOp bits; 0xff means every operation.
    std::uint8_t m_wire_ops{0xFF};

    /// @brief Optional regex pattern checked against string-like field values on validation.
    FieldPattern m_pattern{};

    /// @brief Maximum number of wire-shape entries one field may declare.
    static constexpr std::size_t max_wire_uses = 12;

    /// @brief Structural wire-shape entries; unused slots stay default-initialized.
    std::array<WireUse, max_wire_uses> m_wire_uses{};

    /// @brief Number of populated entries in m_wire_uses.
    std::uint8_t m_wire_use_count{0};

    /// @brief Reject a missing (disengaged optional / null pointer) value on validation.
    bool m_required{false};

    /// @brief Reject an empty (empty string/container/optional) value on validation.
    bool m_non_empty{false};

    /// @brief Optional per-field predicate; receives the address of the field's value.
    bool (*m_validator)(const void*){nullptr};

    /// @brief Query-builder role. `none` keeps this a plain data field.
    QueryRole m_query_role{QueryRole::none};

    /// @brief Join operator for sibling `filter` fields (And by default).
    QueryJoin m_query_join{QueryJoin::And};

    /// @brief Include this field's value in the Behavior cache key.
    bool m_cache_key{false};

    /// @brief Fill with the current epoch string before insert.
    bool m_created_at{false};

    /// @brief Fill with the current epoch string before insert and update.
    bool m_updated_at{false};

    /// @brief Increment this numeric field before update.
    bool m_version{false};

    /// @brief Soft-delete flag: `remove()` flips it and find/list exclude set rows.
    bool m_soft_delete{false};

    /// @brief Cache TTL in seconds. Zero leaves the caller's TTL untouched.
    std::uint64_t m_ttl_seconds{0};

    /** @brief Returns a copy with `m_db` swapped in. */
    [[nodiscard]] constexpr FieldOptions with_db(FieldOptionsDb db_options) const
    {
        auto opt = *this;
        opt.m_db = db_options;
        return opt;
    }

    /** @brief Returns a copy with a wire-key override. */
    [[nodiscard]] constexpr FieldOptions wire_name(std::string_view name) const
    {
        auto opt = *this;
        opt.m_wire_name = FieldWireName{name};
        return opt;
    }

    /** @brief True when `op` is enabled by this field's wire mask. */
    [[nodiscard]] constexpr bool enabled(WireOp op) const noexcept
    {
        return (m_wire_ops & bit(op)) != 0;
    }

    /** @brief First matching WireUse below `m_wire_use_count`, if any. */
    [[nodiscard]] constexpr const WireUse* matched(WireView mask) const noexcept
    {
        for (std::size_t i = 0; i < m_wire_use_count; ++i) {
            if (m_wire_uses[i].matches(mask)) {
                return &m_wire_uses[i];
            }
        }
        return nullptr;
    }

    /** @brief Returns a copy with only the listed wire ops enabled. */
    [[nodiscard]] constexpr FieldOptions only(std::initializer_list<WireOp> ops) const
    {
        auto opt = *this;
        std::uint8_t mask = 0;
        for (const WireOp op: ops) {
            mask = static_cast<std::uint8_t>(mask | bit(op));
        }
        opt.m_wire_ops = mask;
        return opt;
    }

    /** @brief Returns a copy with the listed wire ops disabled. */
    [[nodiscard]] constexpr FieldOptions not_on(std::initializer_list<WireOp> ops) const
    {
        auto opt = *this;
        for (const WireOp op: ops) {
            opt.m_wire_ops = static_cast<std::uint8_t>(opt.m_wire_ops & ~bit(op));
        }
        return opt;
    }

    /** @brief Returns a copy with this field excluded from every wire operation. */
    [[nodiscard]] constexpr FieldOptions none_on_wire() const
    {
        auto opt = *this;
        opt.m_wire_ops = 0;
        return opt;
    }

    /** @brief Returns a copy declaring this field's wire-shape memberships. */
    template<WireUse... Uses>
    [[nodiscard]] constexpr FieldOptions wire() const
    {
        static_assert(sizeof...(Uses) <= max_wire_uses, "too many wire-shape entries");
        auto opt = *this;
        opt.m_wire_uses = {};
        std::size_t index = 0;
        ((opt.m_wire_uses[index++] = Uses), ...);
        opt.m_wire_use_count = static_cast<std::uint8_t>(sizeof...(Uses));
        return opt;
    }

    /** @brief Returns a copy with a validation pattern attached. */
    [[nodiscard]] constexpr FieldOptions pattern(std::string_view value) const
    {
        auto opt = *this;
        opt.m_pattern = FieldPattern{value};
        return opt;
    }

    // ─── FieldOptionsDb convenience wrappers ───────────────────────────────────

    [[nodiscard]] constexpr FieldOptions pk() const
    {
        return with_db(m_db.pk());
    }

    [[nodiscard]] constexpr FieldOptions not_null() const
    {
        return with_db(m_db.not_null());
    }

    [[nodiscard]] constexpr FieldOptions no_insert() const
    {
        return with_db(m_db.no_insert());
    }

    [[nodiscard]] constexpr FieldOptions no_update() const
    {
        return with_db(m_db.no_update());
    }

    [[nodiscard]] constexpr FieldOptions references(const char* table, const char* column) const
    {
        return with_db(m_db.references(table, column));
    }

    [[nodiscard]] constexpr FieldOptions
    collation(Collation value, std::string_view name = {}) const
    {
        return with_db(m_db.collation(value, name));
    }

    /** @brief Marks this field as required. */
    [[nodiscard]] constexpr FieldOptions required() const
    {
        auto opt = *this;
        opt.m_required = true;
        return opt;
    }

    /** @brief Marks this field as non-empty. */
    [[nodiscard]] constexpr FieldOptions non_empty() const
    {
        auto opt = *this;
        opt.m_non_empty = true;
        return opt;
    }

    /** @brief Attaches a per-field validator predicate. */
    [[nodiscard]] constexpr FieldOptions with_validator(bool (*validator)(const void*)) const
    {
        auto opt = *this;
        opt.m_validator = validator;
        return opt;
    }

    [[nodiscard]] constexpr FieldOptions query_filter_and() const
    {
        auto opt = *this;
        opt.m_query_role = QueryRole::filter;
        opt.m_query_join = QueryJoin::And;
        return opt;
    }

    [[nodiscard]] constexpr FieldOptions query_filter_or() const
    {
        auto opt = *this;
        opt.m_query_role = QueryRole::filter;
        opt.m_query_join = QueryJoin::Or;
        return opt;
    }

    [[nodiscard]] constexpr FieldOptions query_limit() const
    {
        auto opt = *this;
        opt.m_query_role = QueryRole::limit;
        return opt;
    }

    [[nodiscard]] constexpr FieldOptions query_offset() const
    {
        auto opt = *this;
        opt.m_query_role = QueryRole::offset;
        return opt;
    }

    [[nodiscard]] constexpr FieldOptions query_order_by() const
    {
        auto opt = *this;
        opt.m_query_role = QueryRole::order;
        return opt;
    }

    [[nodiscard]] constexpr FieldOptions query_ignore() const
    {
        auto opt = *this;
        opt.m_query_role = QueryRole::ignore;
        return opt;
    }

    [[nodiscard]] constexpr FieldOptions cache_key() const
    {
        auto opt = *this;
        opt.m_cache_key = true;
        return opt;
    }

    [[nodiscard]] constexpr FieldOptions ttl(std::uint64_t seconds) const
    {
        auto opt = *this;
        opt.m_ttl_seconds = seconds;
        return opt;
    }

    [[nodiscard]] constexpr FieldOptions created_at() const
    {
        auto opt = *this;
        opt.m_created_at = true;
        return opt;
    }

    [[nodiscard]] constexpr FieldOptions updated_at() const
    {
        auto opt = *this;
        opt.m_updated_at = true;
        return opt;
    }

    [[nodiscard]] constexpr FieldOptions version() const
    {
        auto opt = *this;
        opt.m_version = true;
        return opt;
    }

    [[nodiscard]] constexpr FieldOptions soft_delete() const
    {
        auto opt = *this;
        opt.m_soft_delete = true;
        return opt;
    }

private:
    /** @brief Single-bit mask for one WireOp. */
    [[nodiscard]] constexpr std::uint8_t bit(WireOp op) const noexcept
    {
        return static_cast<std::uint8_t>(1u << static_cast<unsigned>(op));
    }
};

} // namespace serde

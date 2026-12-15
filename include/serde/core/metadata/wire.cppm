module;

export module serde_core:metadata_wire;

import std;

export namespace serde {

/** @brief CRUD/list operations a field may appear on. */
enum class WireOp : std::uint8_t
{
    create,
    read,
    update,
    list,
    del
};

/**
 * @brief Bitmask tag for one wire shape, CRUD and REST bits OR'd as needed.
 * @note Version bits must match exactly; state bits just intersect at lookup time.
 */
enum class WireView : std::uint32_t
{
    // ── CRUD section ───────────────────────────────────────────────────────────
    create = 1u << 0,
    find = 1u << 1,
    update = 1u << 2,
    remove = 1u << 3,
    all_crud = create | find | update | remove,

    // ── REST section ───────────────────────────────────────────────────────────
    post = 1u << 4,
    get = 1u << 5,
    put = 1u << 6,
    patch = 1u << 7,
    query = 1u << 8,
    del = 1u << 9,
    list = 1u << 10,
    filters = 1u << 11,
    aggregate = 1u << 12,
    reverse = 1u << 13,
    all_rest = post | get | put | patch | query | del | list | filters | aggregate | reverse,

    // ── versions ───────────────────────────────────────────────────────────────
    v1 = 1u << 14,
    v2 = 1u << 15,
};

/** @brief Combination of WireView bits. */
using WireViewMask = std::uint32_t;

/** @brief Mask covering the two version bits. */
inline constexpr WireViewMask wire_version_mask =
    static_cast<WireViewMask>(WireView::v1) | static_cast<WireViewMask>(WireView::v2);

/** @brief Mask covering every state bit (CRUD + REST). */
inline constexpr WireViewMask wire_state_mask = ~wire_version_mask;

/** @brief Combines two view bits (or groups) into one structural mask value. */
[[nodiscard]] constexpr WireView operator|(WireView left, WireView right) noexcept
{
    return static_cast<WireView>(
        static_cast<WireViewMask>(left) | static_cast<WireViewMask>(right)
    );
}

/**
 * @brief Structural string-view carrier for a field's wire-name override.
 * @note `std::string_view` is not structural, so this public-member twin rides as an NTTP.
 * @warning Points at caller-owned storage; pass literals or static storage.
 */
class FieldWireName
{
public:
    /// @brief Fixed inline capacity keeps the type structural for use as an NTTP.
    static constexpr std::size_t capacity = 64;

    char m_data[capacity]{};
    std::size_t m_size{0};

    constexpr FieldWireName() = default;

    constexpr FieldWireName(std::string_view value) noexcept :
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

    [[nodiscard]] constexpr std::size_t size() const noexcept
    {
        return m_size;
    }

    [[nodiscard]] constexpr const char* data() const noexcept
    {
        return m_data;
    }

    [[nodiscard]] constexpr std::string_view view() const noexcept
    {
        return {m_data, m_size};
    }

    [[nodiscard]] constexpr operator std::string_view() const noexcept
    {
        return view();
    }

    [[nodiscard]] constexpr bool operator==(std::string_view other) const noexcept
    {
        return view() == other;
    }
};

/** @brief One field's participation in a wire shape: views, order, and optional key override. */
class WireUse
{
public:
    WireView views{};
    std::uint16_t order{};
    FieldWireName name{};

    /** @brief True when this use contributes to `mask`. */
    [[nodiscard]] constexpr bool matches(WireView mask) const noexcept
    {
        const auto views_bits = static_cast<WireViewMask>(views);
        const auto wanted = static_cast<WireViewMask>(mask);
        const auto use_versions = views_bits & wire_version_mask;
        if (use_versions != (wanted & wire_version_mask)) {
            return false;
        }
        const auto use_states = views_bits & wire_state_mask;
        const auto wanted_states = wanted & wire_state_mask;
        return wanted_states == 0 ? use_states != 0 : (use_states & wanted_states) != 0;
    }
};

} // namespace serde

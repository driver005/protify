export module io_base_compressions:qpack_types;

import std;
// Some header that are recommended
constexpr std::string_view QPACK_NEVER_INDEXED[] = {
    "authorization",
    "proxy-authorization",
    "cookie",
    "set-cookie",
};

export namespace io::codec::qpack {

enum class EncodePolicy : std::uint8_t
{
    WITH_INDEXING,
    WITHOUT_INDEXING,
    NEVER_INDEXED,
};

struct HeaderPolicy
{
    [[nodiscard]] static constexpr EncodePolicy for_name(std::string_view name) noexcept;
};

[[nodiscard]] constexpr EncodePolicy HeaderPolicy::for_name(std::string_view name) noexcept
{
    // Check the sensitive-header list first — any hit means the field is flagged
    // never-index before we even look at a table.
    for (auto header: QPACK_NEVER_INDEXED) {
        if (name == header) {
            return EncodePolicy::NEVER_INDEXED;
        }
    }

    // No match, so this header's free to be indexed normally.
    return EncodePolicy::WITH_INDEXING;
}

enum class IndexType : std::uint8_t
{
    STATIC,
    DYNAMIC_RELATIVE,
    DYNAMIC_POST_BASE
};

} // namespace io::codec::qpack


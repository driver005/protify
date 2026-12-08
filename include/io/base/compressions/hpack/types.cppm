module;
#include <type_traits>
export module io_base_compressions:hpack_types;
import std;
import error;
import :hpack_consts;
// Some header that are recommended
constexpr std::string_view HPACK_NEVER_INDEXED[] = {
    "authorization",
    "proxy-authorization",
    "cookie",
    "set-cookie",
};

export namespace io::codec::hpack {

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
    // Walk the sensitive-header list — an exact match means this one's never getting
    // cached in the dynamic table, no cap.
    for (auto header: HPACK_NEVER_INDEXED) {
        if (name == header) {
            return EncodePolicy::NEVER_INDEXED;
        }
    }

    // Nothing sensitive matched, so default to normal indexing.
    return EncodePolicy::WITH_INDEXING;
}
} // namespace io::codec::hpack


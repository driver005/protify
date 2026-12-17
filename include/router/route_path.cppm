export module router:route_path;

import std;

export namespace router {

class RoutePath
{
public:
    /**
     * @brief Wraps `path` so segments and hash can be queried through instance methods.
     * @param path the path view to inspect; must outlive this object.
     */
    explicit constexpr RoutePath(std::string_view path) noexcept :
        m_path{path}
    {
    }

    /**
     * @brief Splits the path on `/`, dropping empty segments.
     * @return lazy view over the non-empty segments.
     */
    [[nodiscard]] constexpr auto split() const noexcept
    {
        return std::views::split(m_path, '/') |
               std::views::transform(
                   [](auto&& rng)
                   {
                       return std::string_view(std::ranges::begin(rng), std::ranges::end(rng));
                   }
               ) |
               std::views::filter(
                   [](std::string_view segment)
                   {
                       return !segment.empty();
                   }
               );
    }

    /**
     * @brief Computes the rolling hash used for sibling lookup.
     * @return the deterministic 32-bit hash of this path.
     */
    [[nodiscard]] constexpr std::uint32_t hash() const noexcept
    {
        // seed value the rolling hash starts from before any bytes get mixed in
        std::uint32_t result = 5'381U;
        // fold every byte of the string into the hash, one at a time — bet, this feeds the sibling
        // probe order in RouterNode::find_child(), so the mixing order here is load-bearing
        for (char chr: m_path) {
            result = (result * 33U) ^ static_cast<std::uint8_t>(chr);
        }
        return result;
    }

private:
    std::string_view m_path;
};

} // namespace router

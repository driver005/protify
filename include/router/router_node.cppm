export module router:router_node;

import std;
import :edge_kind;
import :consts;

export namespace router {

class RouterNode
{
public:
    /// @brief Default-constructs a zeroed-out node with no path and no offsets.
    RouterNode() = default;

    /**
     * @brief Constructs a fully-populated trie node.
     * @param kind the edge kind this node matches as (`Path`, `Param`, or `Wild`).
     * @param path the literal path segment, meaningful only for `Path` nodes.
     * @param children_offset offset into the node table where the children start.
     * @param children_length how many children this node has.
     * @param middleware_offset offset into the middleware pool for this node's slice.
     * @param middleware_size how many middlewares are attached to this node.
     * @param handler_offset offset into the handler pool for this node's handlers.
     * @param handler_mask the packed method-to-slot mask for this node's handlers.
     */
    RouterNode(
        EdgeKind kind,
        std::string_view path,
        std::uint16_t children_offset,
        std::size_t children_length,
        std::uint16_t middleware_offset,
        std::uint8_t middleware_size,
        std::uint16_t handler_offset,
        const HandlerMask& handler_mask
    ) :
        m_kind{kind},
        m_path{path},
        m_children_offset{children_offset},
        m_children_length{children_length},
        m_middleware_offset{middleware_offset},
        m_middleware_length{middleware_size},
        m_handler_offset{handler_offset},
        m_handler_mask{handler_mask}
    {
    }

    /**
     * @brief Finds the child matching `seg`: literal first, then param, then wildcard.
     * @param seg the path segment to match against this node's children.
     * @param table the flat node table the children live in.
     * @param current_index in: this node's index; out: the matched child's index.
     * @warning `current_index` is advanced even on a miss, so it is not restored on failure.
     * @return the matched child, or `std::nullopt` when nothing matches `seg`.
     */
    constexpr std::optional<RouterNode>
    find_child(std::string_view seg, std::span<RouterNode> table, std::size_t& current_index) const
    {
        if (m_children_length == 0) {
            return std::nullopt;
        }

        // Children are a contiguous slice starting at this offset in the flattened table.
        current_index += m_children_offset;

        std::optional<std::size_t> literal_index{std::nullopt};
        std::optional<std::size_t> param_index{std::nullopt};
        std::optional<std::size_t> wild_index{std::nullopt};

        for (std::size_t i = 0; i < m_children_length; ++i) {
            const std::size_t idx = current_index + i;
            if (idx >= table.size()) {
                break;
            }
            auto& node = table[idx];
            switch (node.get_kind()) {
                case EdgeKind::PATH:
                    if (!literal_index && node.get_literal() == seg) {
                        literal_index = idx;
                    }
                    break;
                case EdgeKind::PARAM:
                    if (!param_index) {
                        param_index = idx;
                    }
                    break;
                case EdgeKind::WILD:
                    wild_index = idx;
                    break;
            }
        }

        // Precedence is fixed: exact literal > param > wildcard fallback. The tree build
        // guarantees there is at most one canonical node for each (parent, literal), so no
        // disambiguation heuristics are needed here.
        if (literal_index || param_index || wild_index) {
            current_index = literal_index ? *literal_index
                            : param_index ? *param_index
                                          : *wild_index;
            return std::make_optional(table[current_index]);
        }
        return std::nullopt;
    }

    /**
     * @brief Gets this node's children offset, mutable for build-time fixups.
     * @return mutable reference to the children offset.
     */
    constexpr std::uint16_t& get_data_offset() noexcept
    {
        return m_children_offset;
    }

    /**
     * @brief Gets this node's child count.
     * @return mutable reference to the children length.
     */
    constexpr std::size_t& get_children_length() noexcept
    {
        return m_children_length;
    }

    /**
     * @brief Gets this node's middleware-pool offset.
     * @return mutable reference to the middleware offset.
     */
    constexpr std::uint16_t& get_middleware_offset() noexcept
    {
        return m_middleware_offset;
    }

    /**
     * @brief Gets this node's middleware count.
     * @return mutable reference to the middleware length.
     */
    constexpr std::uint8_t& get_middleware_length() noexcept
    {
        return m_middleware_length;
    }

    /**
     * @brief Gets this node's handler-pool offset.
     * @return mutable reference to the handler offset.
     */
    constexpr std::uint16_t& get_handler_offset() noexcept
    {
        return m_handler_offset;
    }

    /**
     * @brief Gets this node's packed handler mask.
     * @warning Mutable reference behind a `get_` name — mutating it rewires dispatch.
     * @return mutable reference to the handler mask.
     */
    constexpr HandlerMask& get_handler_mask() noexcept
    {
        return m_handler_mask;
    }

    /**
     * @brief Gets this node's edge kind (`Path`, `Param`, or `Wild`).
     * @return mutable reference to the edge kind.
     */
    constexpr EdgeKind& get_kind() noexcept
    {
        return m_kind;
    }

    /**
     * @brief Gets this node's literal path segment.
     * @return the literal view, empty for `Param`/`Wild` nodes.
     */
    constexpr std::string_view get_literal() noexcept
    {
        return m_path;
    }

private:
    EdgeKind m_kind{};
    std::string m_path;
    std::uint16_t m_children_offset{};
    std::size_t m_children_length{};
    std::uint16_t m_middleware_offset{};
    std::uint8_t m_middleware_length{};
    std::uint16_t m_handler_offset{};
    HandlerMask m_handler_mask{HANDLER_MASK};
};

} // namespace router

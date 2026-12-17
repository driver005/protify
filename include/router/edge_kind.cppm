export module router:edge_kind;

import std;

export namespace router {

enum class EdgeKind : std::uint8_t
{
    PATH = 0,
    PARAM = 1,
    WILD = 2
};

} // namespace router

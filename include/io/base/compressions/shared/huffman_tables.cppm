export module io_base_compressions:huffman_tables;
import std;
import error;
import :shared_types;


import :huffman_consts;
export namespace io::shared_codec::huffman {

class TrieNode
{
public:
    int m_child[2] = {-1, -1};
    std::uint32_t m_sym = SYM_NONE;
};

class Trie
{
public:
    std::array<TrieNode, TRIE_CAP> m_nodes{};
    std::size_t m_size = 1;
};

// TODO: make consteval
Trie build_trie()
{
    Trie trie;
    // Walk every symbol's canonical Huffman code and thread it into the trie bit by bit.
    for (auto [sym, entry]: std::views::enumerate(CODES)) {
        const auto [code, len] = entry;
        int cur = 0;
        // MSB-first — each bit either follows an existing child or lazily allocates a new node.
        for (int shift: std::views::iota(0, static_cast<int>(len)) | std::views::reverse) {
            const int BIT = static_cast<int>((code >> shift) & 1);
            if (trie.m_nodes[cur].m_child[BIT] < 0) { // FIXME(clang-tidy): unchecked operator[],
                                                      // consider .at(); non-constant array index
                trie.m_nodes[cur].m_child[BIT] =
                    static_cast<int>(trie.m_size++); // FIXME(clang-tidy): unchecked operator[],
                                                     // consider .at(); non-constant array index
            }
            cur = trie.m_nodes[cur].m_child[BIT]; // FIXME(clang-tidy): unchecked operator[],
                                                  // consider .at(); non-constant array index
        }
        // Landed on the leaf for this code — tag it with the symbol it decodes to.
        trie.m_nodes[cur].m_sym = static_cast<std::uint32_t>(
            sym
        ); // FIXME(clang-tidy): unchecked operator[], consider .at(); non-constant array index
    }
    return trie;
}

template<int W>
class TransTable
{
public:
    static constexpr int CHUNK_COUNT = 1 << W;
    std::array<std::pair<std::uint16_t, std::uint16_t>, TABLE_CAP> m_entries{};
    std::uint16_t m_row_count = 0;
};

// TODO: make consteval
template<int W>
TransTable<W> build_table()
{
    constexpr int CHUNKS = TransTable<W>::CHUNK_COUNT;
    // Build the bit-level trie first — the table below is just this trie collapsed into
    // W-bit-at-a-time transitions.
    Trie trie = build_trie();
    TransTable<W> table;

    // node_to_row maps a trie node to its row in the output table, lazily assigned as nodes
    // get discovered; queue drives the BFS that discovers them.
    std::array<int, TRIE_CAP> node_to_row{};
    node_to_row.fill(-1);
    std::array<int, TRIE_CAP> queue{};
    int q_head = 0;
    int q_tail = 0;

    auto alloc_row = [&](int node) -> int
    {
        const int ROW = static_cast<int>(table.m_row_count++);
        node_to_row[node] = ROW; // FIXME(clang-tidy): unchecked operator[], consider .at();
                                 // non-constant array index
        return ROW;
    };

    // Seed the BFS at the trie root.
    alloc_row(0);
    queue[q_tail++] =
        0; // FIXME(clang-tidy): unchecked operator[], consider .at(); non-constant array index

    // Standard BFS — pop a row's trie node, work out where every possible W-bit chunk sends it.
    while (q_head < q_tail) {
        const int START = queue[q_head++];  // FIXME(clang-tidy): unchecked operator[], consider
                                            // .at(); non-constant array index
        const int ROW = node_to_row[START]; // FIXME(clang-tidy): unchecked operator[], consider
                                            // .at(); non-constant array index

        for (int chunk: std::views::iota(0, CHUNKS)) {
            int cur = START;
            std::uint32_t emitted_sym = SYM_NONE;
            bool invalid = false;

            // Walk this chunk's W bits through the trie, one at a time. Landing on a leaf
            // mid-chunk emits a symbol and resets back to the trie root for the remaining bits.
            for (int shift: std::views::iota(0, W) | std::views::reverse) {
                const int BIT = (chunk >> shift) & 1;
                const int NEXT =
                    trie.m_nodes[cur].m_child[BIT]; // FIXME(clang-tidy): unchecked operator[],
                                                    // consider .at(); non-constant array index
                if (NEXT < 0) {
                    invalid = true;
                    break;
                }
                cur = NEXT;
                if (trie.m_nodes[cur].m_sym !=
                    SYM_NONE) { // FIXME(clang-tidy): unchecked operator[], consider .at();
                                // non-constant array index
                    emitted_sym =
                        trie.m_nodes[cur].m_sym; // FIXME(clang-tidy): unchecked operator[],
                                                 // consider .at(); non-constant array index
                    cur = 0;
                }
            }

            // Invalid chunk (no such Huffman code) gets a sentinel; otherwise record the
            // destination row (allocating one if this node's new) plus whatever symbol emitted.
            const std::size_t SLOT = (static_cast<std::size_t>(ROW) * CHUNKS) + chunk;
            if (invalid) {
                table.m_entries[SLOT] = {
                    0xFF'FFU,
                    0xFF'FFU
                }; // FIXME(clang-tidy): unchecked operator[], consider .at(); non-constant
                   // array index
            } else {
                if (node_to_row[cur] < 0) { // FIXME(clang-tidy): unchecked operator[], consider
                                            // .at(); non-constant array index
                    alloc_row(cur);
                    queue[q_tail++] = cur; // FIXME(clang-tidy): unchecked operator[], consider
                                           // .at(); non-constant array index
                }
                const std::uint16_t SYM16 =
                    (emitted_sym == SYM_NONE) ? 0xFF'FEU : static_cast<std::uint16_t>(emitted_sym);
                table.m_entries[SLOT] = {
                    static_cast<std::uint16_t>(node_to_row[cur]),
                    SYM16
                }; // FIXME(clang-tidy): unchecked operator[], consider .at(); non-constant
                   // array index
            }
        }
    }
    return table;
}

} // namespace io::shared_codec::huffman

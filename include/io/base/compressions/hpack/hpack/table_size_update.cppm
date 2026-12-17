module;
#include <cassert>
#include <iterator>
#include <print>
#include <ranges>
export module io_base_compressions:hpack_table_size_update_adaptor;

export import :hpack_types;
export import :hpack_table;

import interfaces;
import :shared;
import :shared_endian;
import interfaces;


export namespace io::codec::hpack {

template<std::unsigned_integral UInt = std::uint32_t>
class HpackTableSizeUpdateAdaptor :
    public std::ranges::range_adaptor_closure<HpackTableSizeUpdateAdaptor<UInt>>
{
public:
    /**
     * @brief Binds a table to resize when the adaptor runs.
     * @param table table to resize.
     */
    explicit HpackTableSizeUpdateAdaptor(HPackTable& table) noexcept :
        m_table{table}
    {
    }

    /**
     * @brief Resizes the table and emits the matching size update.
     * @param size new max size in bytes.
     * @return lazy range of encoded bytes.
     */
    [[nodiscard]] auto operator()(UInt size) const
    {
        // Apply the resize to the table first, then produce the matching wire bytes —
        // table and wire never get to disagree since this is the only path in.
        m_table.get().set_max_size(size);
        return size | shared_codec::lowlevel::EncodeIntAdaptor<UInt>{
                          5U,
                          shared_codec::PrefixHelper::HPACK_DYNAMIC_TABLE_SIZE_UPDATE
                      };
    }

private:
    std::reference_wrapper<HPackTable> m_table;
};

} // namespace io::codec::hpack

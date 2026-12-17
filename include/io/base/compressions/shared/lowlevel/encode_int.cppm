module;
#include <cstddef>
#include <cstdint>
#include <utility>
export module io_base_compressions:lowlevel_encode_int_adaptor;

import std;
import error;
import :shared_endian;
import :shared_types;
import :shared_huffman;


import :lowlevel_encode_int_view;
export namespace io::shared_codec::lowlevel {

template<std::unsigned_integral UInt = std::uint32_t>
class EncodeIntAdaptor : public std::ranges::range_adaptor_closure<EncodeIntAdaptor<UInt>>
{
public:
    /**
     * @brief Stashes the prefix parameters for reuse.
     * @tparam PrefixType prefix tag type, castable to `std::uint8_t`.
     * @param prefix_size prefix width in bits.
     * @param prefix_data fixed high bits OR'd into the first octet.
     */
    template<typename PrefixType>
        requires CastableToUint8<PrefixType>
    explicit constexpr EncodeIntAdaptor(std::uint8_t prefix_size, PrefixType prefix_data) noexcept :
        m_prefix_size{prefix_size},
        m_prefix{static_cast<std::uint8_t>(prefix_data)}
    {
    }

    /**
     * @brief Turns `data` into a lazy encoded view.
     * @param data value to encode.
     * @return view using this adaptor's stashed prefix parameters.
     */
    [[nodiscard]] EncodeIntView<UInt> operator()(UInt data) const
    {
        return EncodeIntView<UInt>{data, m_prefix_size, m_prefix};
    }

private:
    std::uint8_t m_prefix_size;
    std::uint8_t m_prefix;
};

// decode I from the next N bits
//  if I < 2^N - 1, return I
//  else
//      M = 0
//      repeat
//          B = next octet
//          I = I + (B & 127) * 2^M
//          M = M + 7
//      while B & 128 == 128
//      return I

} // namespace io::shared_codec::lowlevel

export module io_base_compressions:index_calculation;

import std;

export namespace io::shared_codec {

enum class IndexCalculation : std::uint8_t
{
    Q_PACK,
    H_PACK
};

} // namespace io::shared_codec

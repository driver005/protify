module;
// TODO: Remove if std module is fixed i can not switch to libc++ for now so this is really killing
// me
#include <ranges>

export module io_layer_http2:read_settings_adaptor;

import std;
import io_types;
import io_extension_ping;
import error;
import io_base_compressions;
import shared;
import telemetry;
import :consts;
import :frame;


export import :settings_value;

export namespace io::layer::http2 {

class ReadSettingsAdaptor : public std::ranges::range_adaptor_closure<ReadSettingsAdaptor>
{
public:
    /**
     * @brief Defaulted and stateless; nothing to configure for reading settings off the wire.
     */
    explicit constexpr ReadSettingsAdaptor() = default;

    /**
     * @brief Decodes a SETTINGS payload into a fresh `Settings`, one 6-byte pair at a time.
     * @note A trailing partial chunk that isn't a full 6 bytes is silently dropped.
     * @tparam R a viewable range of the raw SETTINGS payload bytes.
     * @param data the payload to decode.
     * @return a fresh `Settings` with every well-formed 6-byte pair applied.
     * @throws error::http::ConnectionError if `Settings::apply()` rejects any pair.
     */
    template<std::ranges::viewable_range R>
    Settings operator()(R&& data) const
    {
        // Slice into 6-byte pairs, drop any trailing partial chunk, decode each into
        // (id, value), then fold every pair onto a fresh Settings via apply().
        return std::ranges::fold_left(
            std::forward<R>(data) | std::views::chunk(6) |
                std::views::filter(
                    [](auto&& chunk)
                    {
                        return std::ranges::distance(chunk) == 6;
                    }
                ) |
                std::views::transform(
                    [](auto&& chunk)
                    {
                        return std::pair{
                            chunk | std::views::take(2) |
                                io::shared_codec::endian::ReadBigEndianAdaptor<std::uint16_t>{},
                            chunk | std::views::drop(2) | std::views::take(4) |
                                io::shared_codec::endian::ReadBigEndianAdaptor<>{}
                        };
                    }
                ),
            Settings{},
            [](Settings acc, auto&& pair)
            {
                acc.apply(pair.first, pair.second);
                return acc;
            }
        );
    }
};

} // namespace io::layer::http2

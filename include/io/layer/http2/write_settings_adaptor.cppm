module;
// TODO: Remove if std module is fixed i can not switch to libc++ for now so this is really killing
// me
#include <ranges>

export module io_layer_http2:write_settings_adaptor;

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

class WriteSettingsAdaptor : public std::ranges::range_adaptor_closure<WriteSettingsAdaptor>
{
public:
    /**
     * @brief Stores the settings instance to encode.
     * @warning Stored by reference; the settings must outlive this adaptor.
     * @param settings the settings to encode.
     */
    explicit constexpr WriteSettingsAdaptor(Settings& settings) :
        m_settings{settings}
    {
    }

    /**
     * @brief Encodes only the settings that differ from spec defaults, as 6-byte pairs.
     * @note ENABLE_PUSH is the odd one out: emitted only when disabled, since `true` is default.
     * @tparam R a viewable range this appends the encoded settings bytes onto.
     * @param range the range to append the encoded settings onto.
     * @return `range` followed by the encoded non-default settings, concatenated.
     */
    template<std::ranges::viewable_range R>
    auto operator()(R&& range) const
    {
        std::vector<std::byte> settings_bytes;

        // Small local helper, lowkey does all the heavy lifting — encodes one id/value pair and
        // appends it to the running buffer.
        auto emit = [&](const std::uint16_t SETTING_ID, const std::uint32_t VALUE)
        {
            auto entry =
                std::views::empty<std::byte> |
                io::shared_codec::endian::WriteBigEndianAdaptor<std::uint16_t>{SETTING_ID} |
                io::shared_codec::endian::WriteBigEndianAdaptor<std::uint32_t>{VALUE} |
                std::ranges::to<std::vector<std::byte>>();

            settings_bytes.insert(settings_bytes.end(), entry.begin(), entry.end());
        };

        // Every field below only gets emitted when it diverges from its spec default — keeps
        // the outgoing SETTINGS frame lean instead of always sending all six.
        if (m_settings.get().get_header_table_size() != DEFAULT_HEADER_TABLE_SIZE) {
            emit(0x1, m_settings.get().get_header_table_size());
        }

        // ENABLE_PUSH is the odd one out — true is the default, so only emit when it's off.
        if (!m_settings.get().get_enable_push()) {
            emit(0x2, 0);
        }

        if (m_settings.get().get_max_concurrent_streams() !=
            std::numeric_limits<std::uint32_t>::max()) {
            emit(0x3, m_settings.get().get_max_concurrent_streams());
        }

        if (m_settings.get().get_initial_window_size() != DEFAULT_INITIAL_WINDOW_SIZE) {
            emit(0x4, m_settings.get().get_initial_window_size());
        }

        if (m_settings.get().get_max_frame_size() >= MIN_FRAME_SIZE) {
            emit(0x5, m_settings.get().get_max_frame_size());
        }

        if (m_settings.get().get_max_header_list_size() !=
            std::numeric_limits<std::uint32_t>::max()) {
            emit(0x6, m_settings.get().get_max_header_list_size());
        }

        // Vendor/extension overrides registered via add_local_setting_override() go out after
        // the six spec fields — this is how an extension's on_local_settings() mutation (e.g.
        // RFC 8441's SETTINGS_ENABLE_CONNECT_PROTOCOL) actually reaches the wire.
        for (const auto& [setting_id, value]: m_settings.get().get_vendor_settings()) {
            emit(setting_id, value);
        }

        return std::views::concat(std::forward<R>(range), std::move(settings_bytes));
    }

private:
    std::reference_wrapper<Settings> m_settings;
};

} // namespace io::layer::http2

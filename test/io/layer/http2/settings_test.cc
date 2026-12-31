#include <gtest/gtest.h>

import std;
import io_layer_http2;
import io_types;
import io_buffering;
import shared;
import error;
import interfaces;
import telemetry;
import io_base_compressions;

namespace io::layer::http2::tests {


TEST(Settings_defaults, starts_at_RFC_9113_spec_defaults)
{
        telemetry::Telemetry telemetry;
        Settings settings{telemetry};

        EXPECT_TRUE((settings.get_header_table_size() == DEFAULT_HEADER_TABLE_SIZE));
        EXPECT_TRUE((settings.get_enable_push()));
        EXPECT_TRUE((settings.get_max_concurrent_streams() == 100U));
        EXPECT_TRUE((settings.get_initial_window_size() == DEFAULT_INITIAL_WINDOW_SIZE));
        EXPECT_TRUE((settings.get_max_frame_size() == MIN_FRAME_SIZE));
        EXPECT_TRUE((settings.get_max_header_list_size() == std::numeric_limits<std::uint32_t>::max()));
        EXPECT_TRUE((not settings.is_finished()));
        EXPECT_TRUE((not settings.is_acknowledged()));
        EXPECT_TRUE((settings.get_vendor_settings().empty()));
    
}

TEST(Settings_apply, applies_every_recognized_setting_id_to_its_matching_field)
{
        telemetry::Telemetry telemetry;
        Settings settings{telemetry};

        settings.apply(0x1, 8'192);
        settings.apply(0x2, 0);
        settings.apply(0x3, 50);
        settings.apply(0x4, 1'000);
        settings.apply(0x5, 20'000);
        settings.apply(0x6, 4'000);

        EXPECT_TRUE((settings.get_header_table_size() == 8'192U));
        EXPECT_TRUE((not settings.get_enable_push()));
        EXPECT_TRUE((settings.get_max_concurrent_streams() == 50U));
        EXPECT_TRUE((settings.get_initial_window_size() == 1'000U));
        EXPECT_TRUE((settings.get_max_frame_size() == 20'000U));
        EXPECT_TRUE((settings.get_max_header_list_size() == 4'000U));
    
}

TEST(Settings_apply, rejects_ENABLE_PUSH_values_other_than_0_or_1)
{
        telemetry::Telemetry telemetry;
        Settings settings{telemetry};
        EXPECT_THROW(([&]
                {
                    settings.apply(0x2, 2);
                }()), error::http::ConnectionError);
    
}

TEST(Settings_apply, rejects_INITIAL_WINDOW_SIZE_past_2_31_1)
{
        telemetry::Telemetry telemetry;
        Settings settings{telemetry};
        EXPECT_THROW(([&]
                {
                    settings.apply(0x4, MAX_INITIAL_WINDOW_SIZE + 1);
                }()), error::http::ConnectionError);
        EXPECT_NO_THROW(([&]
            {
                settings.apply(0x4, MAX_INITIAL_WINDOW_SIZE);
            }()));
    
}

TEST(Settings_apply, rejects_MAX_FRAME_SIZE_outside_16384_2_24_1)
{
        telemetry::Telemetry telemetry;
        Settings settings{telemetry};
        EXPECT_THROW(([&]
                {
                    settings.apply(0x5, MIN_FRAME_SIZE - 1);
                }()), error::http::ConnectionError);
        EXPECT_THROW(([&]
                {
                    settings.apply(0x5, MAX_FRAME_SIZE + 1);
                }()), error::http::ConnectionError);
        EXPECT_NO_THROW(([&]
            {
                settings.apply(0x5, MIN_FRAME_SIZE);
            }()));
    
}

TEST(Settings_apply, records_unknown_setting_ids_as_vendor_settings_instead_of_rejecting)
{
        telemetry::Telemetry telemetry;
        Settings settings{telemetry};
        settings.apply(0x8, 1);

        EXPECT_TRUE((settings.get_vendor_settings().size() == 1U));
        EXPECT_TRUE((settings.get_vendor_settings()[0].first == 0x8));
        EXPECT_TRUE((settings.get_vendor_settings()[0].second == 1U));
    
}

TEST(Settings_apply_all, copies_the_six_negotiable_fields_and_vendor_settings_leaving_lifecycle_state_untouched)
{
        telemetry::Telemetry telemetry;
        Settings source{telemetry};
        source.apply(0x1, 8'192);
        source.apply(0x3, 10);
        source.apply(0x9, 42);

        Settings target{telemetry};
        target.set_last_stream_id(7);
        target.set_state(SettingsState::ACKNOWLEDGED);
        target.set_delta_window_on_settings(5);

        target.apply_all(source);

        EXPECT_TRUE((target.get_header_table_size() == 8'192U));
        EXPECT_TRUE((target.get_max_concurrent_streams() == 10U));
        EXPECT_TRUE((target.get_vendor_settings().size() == 1U));
        EXPECT_TRUE((target.get_vendor_settings()[0].first == 0x9));

        // Lifecycle state deliberately untouched by apply_all().
        EXPECT_TRUE((target.get_last_stream_id() == 7U));
        EXPECT_TRUE((target.is_acknowledged()));
        EXPECT_TRUE((target.get_delta_window_on_settings() == 5));
    
}

TEST(Settings_local_overrides_lifecycle, add_local_setting_override_records_a_vendor_id_value_pair)
{
        telemetry::Telemetry telemetry;
        Settings settings{telemetry};
        settings.add_local_setting_override(0x8, 1);

        EXPECT_TRUE((settings.get_vendor_settings().size() == 1U));
        EXPECT_TRUE((settings.get_vendor_settings()[0] == std::pair<std::uint16_t, std::uint32_t>{0x8, 1}));
    
}

TEST(Settings_local_overrides_lifecycle, set_last_stream_id_get_last_stream_id_round_trip)
{
        telemetry::Telemetry telemetry;
        Settings settings{telemetry};
        settings.set_last_stream_id(99);
        EXPECT_TRUE((settings.get_last_stream_id() == 99U));
    
}

TEST(Settings_local_overrides_lifecycle, set_delta_window_on_settings_get_delta_window_on_settings_round_trip)
{
        telemetry::Telemetry telemetry;
        Settings settings{telemetry};
        settings.set_delta_window_on_settings(-500);
        EXPECT_TRUE((settings.get_delta_window_on_settings() == -500));
    
}

TEST(Settings_local_overrides_lifecycle, set_state_drives_is_finished_is_acknowledged)
{
        telemetry::Telemetry telemetry;
        Settings settings{telemetry};
        EXPECT_TRUE((not settings.is_finished()));
        EXPECT_TRUE((not settings.is_acknowledged()));

        settings.set_state(SettingsState::ACKNOWLEDGED);
        EXPECT_TRUE((settings.is_acknowledged()));
        EXPECT_TRUE((not settings.is_finished()));

        settings.set_state(SettingsState::IMPLEMENTED);
        EXPECT_TRUE((settings.is_finished()));
    
}

TEST(Settings_local_overrides_lifecycle, next_stream_id_bumps_by_2_and_stays_odd_parity)
{
        telemetry::Telemetry telemetry;
        Settings settings{telemetry};
        settings.set_last_stream_id(1);

        EXPECT_TRUE((settings.next_stream_id() == 3U));
        EXPECT_TRUE((settings.next_stream_id() == 5U));
        EXPECT_TRUE((settings.get_last_stream_id() == 5U));
    
}

TEST(Settings_generate_ack, builds_a_bare_SETTINGS_ACK_frame_with_no_payload)
{
        telemetry::Telemetry telemetry;
        auto ack = Settings::generate_ack(telemetry);

        EXPECT_TRUE((ack.get_type() == types::FrameType::SETTINGS));
        EXPECT_TRUE((ack.get_flags() == types::Flags::ACK));
        EXPECT_TRUE((ack.get_stream_id() == 0U));
        EXPECT_TRUE((ack.get_length() == 0U));
    
}

TEST(SettingsState_formatter, formats_every_known_state_by_name_unknown_as_UNKNOWN)
{
        telemetry::Telemetry telemetry;
        EXPECT_TRUE((std::format("{}", SettingsState::UNACKNOWLEDGED) == "UNACKNOWLEDGED"));
        EXPECT_TRUE((std::format("{}", SettingsState::ACKNOWLEDGED) == "ACKNOWLEDGED"));
        EXPECT_TRUE((std::format("{}", SettingsState::IMPLEMENTED) == "IMPLEMENTED"));

        auto bogus = static_cast<SettingsState>(99);
        EXPECT_TRUE((std::format("{}", bogus) == "UNKNOWN"));
    
}

TEST(ReadSettingsAdaptor_WriteSettingsAdaptor, decodes_6_byte_id_value_pairs_dropping_a_trailing_partial_chunk)
{
        telemetry::Telemetry telemetry;
        std::vector<std::byte> bytes;

        auto append_pair = [&](std::uint16_t setting_id, std::uint32_t value)
        {
            auto entry = std::views::empty<std::byte> |
                         io::shared_codec::endian::WriteBigEndianAdaptor<std::uint16_t>{setting_id} |
                         io::shared_codec::endian::WriteBigEndianAdaptor<std::uint32_t>{value} |
                         std::ranges::to<std::vector<std::byte>>();
            bytes.insert(bytes.end(), entry.begin(), entry.end());
        };

        append_pair(0x1, 8'192);
        append_pair(0x3, 10);
        // Trailing partial chunk (3 bytes) — dropped, not decoded.
        bytes.insert(bytes.end(), 3, std::byte{0});

        auto decoded = bytes | ReadSettingsAdaptor{telemetry};

        EXPECT_TRUE((decoded.get_header_table_size() == 8'192U));
        EXPECT_TRUE((decoded.get_max_concurrent_streams() == 10U));
    
}

TEST(ReadSettingsAdaptor_WriteSettingsAdaptor, encodes_only_settings_that_diverge_from_spec_defaults_round_tripping_through_Read)
{
        telemetry::Telemetry telemetry;
        Settings settings{telemetry};

        auto bytes = std::views::empty<std::byte> | WriteSettingsAdaptor{settings} |
                     std::ranges::to<std::vector<std::byte>>();

        // MAX_CONCURRENT_STREAMS and MAX_FRAME_SIZE always get emitted per the adaptor's
        // own comparison logic (see WriteSettingsAdaptor::operator() in this file) — two
        // 6-byte entries even for an otherwise-default Settings.
        EXPECT_TRUE((bytes.size() == 12U));

        auto decoded = bytes | ReadSettingsAdaptor{telemetry};
        EXPECT_TRUE((decoded.get_max_concurrent_streams() == settings.get_max_concurrent_streams()));
        EXPECT_TRUE((decoded.get_max_frame_size() == settings.get_max_frame_size()));
    
}

TEST(ReadSettingsAdaptor_WriteSettingsAdaptor, emits_a_changed_HEADER_TABLE_SIZE_and_disabled_ENABLE_PUSH)
{
        telemetry::Telemetry telemetry;
        Settings settings{telemetry};
        settings.apply(0x1, 8'192);
        settings.apply(0x2, 0);

        auto bytes = std::views::empty<std::byte> | WriteSettingsAdaptor{settings} |
                     std::ranges::to<std::vector<std::byte>>();

        auto decoded = bytes | ReadSettingsAdaptor{telemetry};
        EXPECT_TRUE((decoded.get_header_table_size() == 8'192U));
        EXPECT_TRUE((not decoded.get_enable_push()));
    
}

TEST(ReadSettingsAdaptor_WriteSettingsAdaptor, vendor_extension_overrides_are_appended_after_the_six_spec_fields)
{
        telemetry::Telemetry telemetry;
        Settings settings{telemetry};
        settings.add_local_setting_override(0x8, 1);

        auto bytes = std::views::empty<std::byte> | WriteSettingsAdaptor{settings} |
                     std::ranges::to<std::vector<std::byte>>();

        auto decoded = bytes | ReadSettingsAdaptor{telemetry};
        EXPECT_TRUE((decoded.get_vendor_settings().size() == 1U));
        EXPECT_TRUE((decoded.get_vendor_settings()[0] == std::pair<std::uint16_t, std::uint32_t>{0x8, 1}));
    
}

} // namespace io::layer::http2::tests

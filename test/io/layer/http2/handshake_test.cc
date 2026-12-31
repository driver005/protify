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

namespace io::layer::http2::handshake_tests {


/// @brief Builds a BufferReader wrapping exactly `bytes` — same helper shape used across this
/// module's other partitions (see stream.cppm's make_reader).
static std::unique_ptr<::io::buffering::BufferReader>
make_reader(const std::vector<std::byte>& bytes)
{
    auto* node = new ::io::buffering::BufferNode(bytes.size());
    for (auto b: bytes) {
        node->push_back(b);
    }
    auto reader = std::make_unique<::io::buffering::BufferReader>();
    reader->push_back(node);
    return reader;
}

TEST(Handshake_true_server, process_sends_the_local_SETTINGS_exactly_once_even_across_repeated_AWAITING_PREFACE_calls)
{
        telemetry::Telemetry telemetry;
        Settings local{telemetry};
        int send_calls = 0;
        std::vector<std::byte> last_bytes;
        shared::SendCallback submiter = [&](::io::buffering::BufferNode&& node)
        {
            ++send_calls;
            last_bytes.assign(node.get_data(), node.get_data() + node.get_written());
        };
        Handshake<true> handshake{local, std::move(submiter), telemetry};
        HttpExtensionRegistry registry;

        std::vector<std::byte> partial(10, std::byte{0});
        auto reader = make_reader(partial);

        auto state1 = handshake.process(*reader, registry);
        EXPECT_TRUE((state1 == HandshakeState::AWAITING_PREFACE));
        EXPECT_TRUE((send_calls == 1));

        auto state2 = handshake.process(*reader, registry);
        EXPECT_TRUE((state2 == HandshakeState::AWAITING_PREFACE));
        EXPECT_TRUE((send_calls == 1)); // guarded by m_sent_settings — no double-send

        auto header = last_bytes | ReadFrameHeaderAdaptor{local.get_max_frame_size()};
        EXPECT_TRUE((header.get_type() == types::FrameType::SETTINGS));
        EXPECT_TRUE((header.get_stream_id() == 0U));
    
}

TEST(Handshake_true_server, process_with_a_full_valid_preface_returns_COMPLETED_and_consumes_exactly_the_preface_bytes)
{
        telemetry::Telemetry telemetry;
        Settings local{telemetry};
        shared::SendCallback submiter = [](::io::buffering::BufferNode&& /*node*/) {};
        Handshake<true> handshake{local, std::move(submiter), telemetry};
        HttpExtensionRegistry registry;

        std::vector<std::byte> bytes(
            HTTP2_CONNECTION_PREFACE.begin(),
            HTTP2_CONNECTION_PREFACE.end()
        );
        bytes.push_back(std::byte{0xAA}); // trailing byte, should survive untouched
        auto reader = make_reader(bytes);

        auto state = handshake.process(*reader, registry);
        EXPECT_TRUE((state == HandshakeState::COMPLETED));
        EXPECT_TRUE((reader->size() == 1U));
    
}

TEST(Handshake_true_server, process_with_a_mismatched_preface_returns_PREFACE_ERROR)
{
        telemetry::Telemetry telemetry;
        Settings local{telemetry};
        shared::SendCallback submiter = [](::io::buffering::BufferNode&& /*node*/) {};
        Handshake<true> handshake{local, std::move(submiter), telemetry};
        HttpExtensionRegistry registry;

        std::vector<std::byte> bytes(24, std::byte{0x00});
        auto reader = make_reader(bytes);

        auto state = handshake.process(*reader, registry);
        EXPECT_TRUE((state == HandshakeState::PREFACE_ERROR));
    
}

TEST(Handshake_false_client, process_always_returns_COMPLETED_and_sends_preface_SETTINGS_exactly_once)
{
        telemetry::Telemetry telemetry;
        Settings local{telemetry};
        int send_calls = 0;
        std::vector<std::byte> last_bytes;
        shared::SendCallback submiter = [&](::io::buffering::BufferNode&& node)
        {
            ++send_calls;
            last_bytes.assign(node.get_data(), node.get_data() + node.get_written());
        };
        Handshake<false> handshake{local, std::move(submiter), telemetry};
        HttpExtensionRegistry registry;

        auto state1 = handshake.process(registry);
        EXPECT_TRUE((state1 == HandshakeState::COMPLETED));
        EXPECT_TRUE((send_calls == 1));

        auto state2 = handshake.process(registry);
        EXPECT_TRUE((state2 == HandshakeState::COMPLETED));
        EXPECT_TRUE((send_calls == 1)); // guarded by m_sent_settings — no double-send

        EXPECT_TRUE((last_bytes.size() >= HTTP2_CONNECTION_PREFACE.size()));
        EXPECT_TRUE((std::ranges::equal(
                std::span(last_bytes).first(HTTP2_CONNECTION_PREFACE.size()),
                HTTP2_CONNECTION_PREFACE
            )));

        auto header = std::span(last_bytes).subspan(HTTP2_CONNECTION_PREFACE.size()) |
                      ReadFrameHeaderAdaptor{local.get_max_frame_size()};
        EXPECT_TRUE((header.get_type() == types::FrameType::SETTINGS));
        EXPECT_TRUE((header.get_stream_id() == 0U));
    
}

} // namespace io::layer::http2::handshake_tests

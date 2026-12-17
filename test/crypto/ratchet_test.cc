#include <gtest/gtest.h>

import std;
import crypto;
import error;

using namespace crypto;
using io::error::crypto::CryptoError;
using io::error::crypto::ErrorCode;

namespace {

template<typename Fn>
void expect_error_code(Fn&& fn, ErrorCode expected_code)
{
    try {
        fn();
        FAIL() << "expected CryptoError";
    } catch (const CryptoError& error) {
        EXPECT_EQ(error.code(), expected_code);
    }
}

std::vector<std::byte> bytes_of(std::string_view text)
{
    std::vector<std::byte> out;
    out.reserve(text.size());
    for (const char c: text) {
        out.push_back(static_cast<std::byte>(static_cast<unsigned char>(c)));
    }
    return out;
}

std::string string_of(std::span<const std::byte> bytes)
{
    std::string out;
    out.reserve(bytes.size());
    for (const std::byte value: bytes) {
        out.push_back(static_cast<char>(std::to_integer<unsigned char>(value)));
    }
    return out;
}

std::pair<DoubleRatchet, DoubleRatchet> make_ratchet_pair(
    SodiumRuntime& runtime,
    RatchetConfig config
)
{
    SecretKey shared_secret{runtime};
    X25519KeyPair responder_key{runtime};
    const auto ad = bytes_of("associated-data");
    DoubleRatchet initiator = DoubleRatchet::initiator(
        runtime,
        config,
        shared_secret.clone(),
        responder_key.public_key(),
        ad
    );
    DoubleRatchet responder = DoubleRatchet::responder(
        runtime,
        std::move(config),
        std::move(shared_secret),
        responder_key.clone(),
        ad
    );
    return {std::move(initiator), std::move(responder)};
}

TEST(ChainKey, PrecomputesNextMessageKeyAndAdvances)
{
    SodiumRuntime runtime;
    std::array<std::byte, 32> initial{};
    for (std::size_t i = 0; i < initial.size(); ++i) {
        initial[i] = static_cast<std::byte>((i + 1U) & 0xffU);
    }
    SecretKey original{std::span<const std::byte>{initial}};
    ChainKey chain{runtime, original.clone()};
    ChainKey initial_clone = chain.clone();

    const std::array<std::byte, 1> message_tag{std::byte{0x01}};
    std::array<std::byte, 32> expected_message{};
    runtime.hmac_sha256(
        original.span(),
        message_tag,
        expected_message
    );
    EXPECT_TRUE(runtime.constant_time_equal(
        chain.next_message_key().span(),
        expected_message
    ));
    EXPECT_TRUE(runtime.constant_time_equal(
        initial_clone.next_message_key().span(),
        expected_message
    ));

    SecretKey first = chain.advance();
    EXPECT_TRUE(runtime.constant_time_equal(first.span(), expected_message));

    const std::array<std::byte, 1> chain_tag{std::byte{0x02}};
    std::array<std::byte, 32> next_chain{};
    runtime.hmac_sha256(
        original.span(),
        chain_tag,
        next_chain
    );
    std::array<std::byte, 32> second_message{};
    runtime.hmac_sha256(
        std::span<const std::byte>{next_chain},
        message_tag,
        second_message
    );

    ChainKey after_first = chain.clone();
    EXPECT_TRUE(runtime.constant_time_equal(
        after_first.next_message_key().span(),
        second_message
    ));
    SecretKey second = chain.advance();
    EXPECT_TRUE(runtime.constant_time_equal(second.span(), second_message));
    EXPECT_FALSE(runtime.constant_time_equal(first.span(), second.span()));
}

TEST(DoubleRatchet, EncryptsAndDecryptsBothDirectionsAcrossDhRatchet)
{
    SodiumRuntime runtime;
    RatchetConfig config{
        .max_skip = 10,
        .max_stored_skipped_keys = 10,
        .max_message_size = 4'096
    };
    auto [initiator, responder] = make_ratchet_pair(runtime, config);
    const auto app_ad = bytes_of("app");

    const auto first = initiator.encrypt(bytes_of("first"), app_ad);
    EXPECT_EQ(string_of(responder.decrypt(first, app_ad)), "first");

    const auto reply = responder.encrypt(bytes_of("reply"), app_ad);
    EXPECT_EQ(string_of(initiator.decrypt(reply, app_ad)), "reply");

    const auto third = initiator.encrypt(bytes_of("third"), app_ad);
    EXPECT_EQ(string_of(responder.decrypt(third, app_ad)), "third");
}

TEST(DoubleRatchet, HandlesOutOfOrderMessagesAndRejectsReplay)
{
    SodiumRuntime runtime;
    RatchetConfig config{
        .max_skip = 10,
        .max_stored_skipped_keys = 10,
        .max_message_size = 4'096
    };
    auto [initiator, responder] = make_ratchet_pair(runtime, config);

    auto m0 = initiator.encrypt(bytes_of("m0"));
    auto m1 = initiator.encrypt(bytes_of("m1"));
    auto m2 = initiator.encrypt(bytes_of("m2"));

    EXPECT_EQ(string_of(responder.decrypt(m2)), "m2");
    EXPECT_EQ(responder.skipped_key_count(), 2U);
    EXPECT_EQ(string_of(responder.decrypt(m0)), "m0");
    EXPECT_EQ(responder.skipped_key_count(), 1U);
    EXPECT_EQ(string_of(responder.decrypt(m1)), "m1");
    EXPECT_EQ(responder.skipped_key_count(), 0U);
    expect_error_code(
        [&] { (void) responder.decrypt(m0); },
        ErrorCode::ReplayDetected
    );
    expect_error_code(
        [&] { (void) responder.decrypt(m2); },
        ErrorCode::ReplayDetected
    );
}

TEST(DoubleRatchet, RejectsTooManySkippedKeysAndClearsSkippedCache)
{
    SodiumRuntime runtime;
    RatchetConfig config{
        .max_skip = 2,
        .max_stored_skipped_keys = 2,
        .max_message_size = 4'096
    };
    auto [initiator, responder] = make_ratchet_pair(runtime, config);

    std::vector<RatchetMessage> messages;
    for (int i = 0; i < 6; ++i) {
        messages.push_back(initiator.encrypt(bytes_of(std::to_string(i))));
    }

    EXPECT_EQ(string_of(responder.decrypt(messages[2])), "2");
    EXPECT_EQ(responder.skipped_key_count(), 2U);

    expect_error_code(
        [&] { (void) responder.decrypt(messages[5]); },
        ErrorCode::TooManySkippedKeys
    );
    EXPECT_EQ(responder.skipped_key_count(), 0U);

    // Ratchet counters stay intact; a message at the current counter still works.
    EXPECT_EQ(string_of(responder.decrypt(messages[3])), "3");
}

TEST(DoubleRatchet, TamperedCiphertextRollsBackState)
{
    SodiumRuntime runtime;
    RatchetConfig config{
        .max_skip = 10,
        .max_stored_skipped_keys = 10,
        .max_message_size = 4'096
    };
    auto [initiator, responder] = make_ratchet_pair(runtime, config);

    auto first = initiator.encrypt(bytes_of("first"));
    auto second = initiator.encrypt(bytes_of("second"));
    auto serialized = first.serialize();
    serialized.back() = serialized.back() ^ std::byte{1};
    const auto tampered = RatchetMessage::parse(serialized, config.max_message_size);

    expect_error_code(
        [&] { (void) responder.decrypt(tampered); },
        ErrorCode::DecryptionFailed
    );
    EXPECT_EQ(string_of(responder.decrypt(first)), "first");
    EXPECT_EQ(string_of(responder.decrypt(second)), "second");
}

TEST(DoubleRatchet, ValidatesMessageEncodingAndSizeLimits)
{
    SodiumRuntime runtime;
    RatchetConfig config{
        .max_skip = 10,
        .max_stored_skipped_keys = 10,
        .max_message_size = 256
    };
    auto [initiator, responder] = make_ratchet_pair(runtime, config);

    const auto message = initiator.encrypt(bytes_of("hello"));
    const auto serialized = message.serialize();
    const auto parsed = RatchetMessage::parse(serialized, config.max_message_size);
    EXPECT_EQ(string_of(responder.decrypt(parsed)), "hello");

    expect_error_code(
        [&] { (void) RatchetMessage::parse(std::span<const std::byte>{serialized}.first(20), 256); },
        ErrorCode::InvalidMessage
    );
    expect_error_code(
        [&] { (void) RatchetMessage::parse(serialized, 32); },
        ErrorCode::MessageTooLarge
    );
    expect_error_code(
        [&] {
            std::array<std::byte, 20> short_header{};
            (void) RatchetHeader::from_bytes(short_header);
        },
        ErrorCode::InvalidHeader
    );
    expect_error_code(
        [&] { (void) initiator.encrypt(std::vector<std::byte>(256, std::byte{1})); },
        ErrorCode::MessageTooLarge
    );
}

TEST(DoubleRatchet, SupportsEmptyPlaintext)
{
    SodiumRuntime runtime;
    RatchetConfig config{
        .max_skip = 10,
        .max_stored_skipped_keys = 10,
        .max_message_size = 4'096
    };
    auto [initiator, responder] = make_ratchet_pair(runtime, config);

    const auto message = initiator.encrypt(std::span<const std::byte>{});
    EXPECT_TRUE(responder.decrypt(message).empty());
}

TEST(DoubleRatchet, DecryptsDelayedOldChainMessagesAfterDhRatchet)
{
    SodiumRuntime runtime;
    RatchetConfig config{
        .max_skip = 10,
        .max_stored_skipped_keys = 10,
        .max_message_size = 4'096
    };
    auto [initiator, responder] = make_ratchet_pair(runtime, config);

    auto m0 = initiator.encrypt(bytes_of("m0"));
    auto m1 = initiator.encrypt(bytes_of("m1"));
    auto m2 = initiator.encrypt(bytes_of("m2"));
    EXPECT_EQ(string_of(responder.decrypt(m0)), "m0");

    auto reply = responder.encrypt(bytes_of("reply"));
    EXPECT_EQ(string_of(initiator.decrypt(reply)), "reply");

    auto next = initiator.encrypt(bytes_of("next"));
    EXPECT_EQ(string_of(responder.decrypt(next)), "next");
    EXPECT_EQ(string_of(responder.decrypt(m1)), "m1");
    EXPECT_EQ(string_of(responder.decrypt(m2)), "m2");
}

TEST(DoubleRatchet, RejectsMalformedConfig)
{
    expect_error_code(
        [] {
            RatchetConfig config{
                .max_skip = 0,
                .max_stored_skipped_keys = 1,
                .max_message_size = 1'024
            };
            config.validate();
        },
        ErrorCode::InvalidArgument
    );
}

} // namespace

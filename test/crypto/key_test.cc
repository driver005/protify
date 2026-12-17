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

void fill_pattern(std::vector<std::byte>& bytes)
{
    for (std::size_t i = 0; i < bytes.size(); ++i) {
        bytes[i] = static_cast<std::byte>((i * 17U + 3U) & 0xffU);
    }
}

TEST(KeyStore, TracksIdentitySignedPrekeysAndOneTimePrekeys)
{
    SodiumRuntime runtime;
    KeyStore store{runtime, KeyStoreOptions{2, 1, 1}};

    EXPECT_FALSE(store.has_identity());
    expect_error_code([&] { (void) store.identity(); }, ErrorCode::KeyNotFound);
    expect_error_code([&] { (void) store.rotate_signed_prekey(); }, ErrorCode::KeyNotFound);

    store.generate_identity();
    EXPECT_TRUE(store.has_identity());

    const auto first_signed = store.rotate_signed_prekey();
    const auto second_signed = store.rotate_signed_prekey();
    const auto third_signed = store.rotate_signed_prekey();
    EXPECT_EQ(first_signed.id(), 1U);
    EXPECT_EQ(second_signed.id(), 2U);
    EXPECT_EQ(third_signed.id(), 3U);
    EXPECT_EQ(store.find_signed_prekey(1), nullptr);
    EXPECT_NE(store.find_signed_prekey(2), nullptr);
    EXPECT_NE(store.find_signed_prekey(3), nullptr);

    const auto one_time = store.generate_one_time_prekeys(2);
    ASSERT_EQ(one_time.size(), 2U);
    EXPECT_EQ(one_time[0].id(), 1U);
    EXPECT_EQ(one_time[1].id(), 2U);
    EXPECT_EQ(store.available_one_time_prekeys(), 2U);
    expect_error_code(
        [&] { (void) store.generate_one_time_prekeys(1); },
        ErrorCode::KeyLimitReached
    );

    const auto bundle = store.local_bundle(2);
    ASSERT_TRUE(bundle.one_time_pre_key().has_value());
    EXPECT_EQ(bundle.one_time_pre_key()->id(), 2U);
    EXPECT_EQ(bundle.signed_pre_key().id(), 3U);

    auto consumed = store.consume_one_time_prekey(1);
    EXPECT_EQ(consumed->id(), 1U);
    EXPECT_EQ(store.available_one_time_prekeys(), 1U);
    expect_error_code(
        [&] { (void) store.consume_one_time_prekey(1); },
        ErrorCode::KeyNotFound
    );

    store.clear();
    EXPECT_FALSE(store.has_identity());
    EXPECT_EQ(store.available_one_time_prekeys(), 0U);
    EXPECT_EQ(store.find_signed_prekey(3), nullptr);
}

TEST(KeyStore, RejectsIdOverflowBeforePartialGeneration)
{
    SodiumRuntime runtime;
    KeyStore store{
        runtime,
        KeyStoreOptions{
            .max_one_time_prekeys = 2,
            .initial_one_time_prekey_id = std::numeric_limits<std::uint32_t>::max(),
            .initial_signed_prekey_id = std::numeric_limits<std::uint32_t>::max()
        }
    };
    store.generate_identity();

    expect_error_code(
        [&] { (void) store.generate_one_time_prekeys(2); },
        ErrorCode::KeyIdOverflow
    );
    EXPECT_EQ(store.available_one_time_prekeys(), 0U);
    EXPECT_EQ(store.generate_one_time_prekeys(1).size(), 1U);
    expect_error_code(
        [&] { (void) store.generate_one_time_prekeys(1); },
        ErrorCode::KeyIdOverflow
    );

    EXPECT_EQ(store.rotate_signed_prekey().id(), std::numeric_limits<std::uint32_t>::max());
    expect_error_code(
        [&] { (void) store.rotate_signed_prekey(); },
        ErrorCode::KeyIdOverflow
    );
}

TEST(KeyExchange, InitiatorAndResponderAgreeAndConsumeOneTimePrekey)
{
    SodiumRuntime runtime;
    KeyStore alice_keys{runtime};
    KeyStore bob_keys{runtime};
    alice_keys.generate_identity();
    bob_keys.generate_identity();
    (void) bob_keys.rotate_signed_prekey();
    (void) bob_keys.generate_one_time_prekeys(1);
    const auto bundle = bob_keys.local_bundle(1);

    KeyExchange alice_exchange{runtime, alice_keys};
    KeyExchange bob_exchange{runtime, bob_keys};

    auto initiator_output = alice_exchange.initiate(bundle);
    auto alice_agreement = initiator_output.take_agreement();
    const auto alice_secret = alice_agreement.take_shared_secret();
    const auto alice_ad = alice_agreement.associated_data();

    auto bob_agreement = bob_exchange.respond(initiator_output.initiation());
    const auto bob_secret = bob_agreement.take_shared_secret();
    const auto bob_ad = bob_agreement.associated_data();

    EXPECT_TRUE(runtime.constant_time_equal(alice_secret.span(), bob_secret.span()));
    EXPECT_EQ(alice_ad, bob_ad);
    EXPECT_EQ(bob_keys.available_one_time_prekeys(), 0U);
    expect_error_code(
        [&] { (void) bob_exchange.respond(initiator_output.initiation()); },
        ErrorCode::KeyNotFound
    );
}

TEST(KeyExchange, RejectsBadSignedPrekeySignature)
{
    SodiumRuntime runtime;
    KeyStore alice_keys{runtime};
    KeyStore bob_keys{runtime};
    alice_keys.generate_identity();
    bob_keys.generate_identity();
    (void) bob_keys.rotate_signed_prekey();
    const auto bundle = bob_keys.local_bundle();

    auto signature_bytes = bundle.signed_pre_key().signature().bytes();
    signature_bytes[0] = signature_bytes[0] ^ std::byte{1};
    PreKeyBundle tampered{
        bundle.identity_signing_key(),
        SignedPreKeyPublic{
            bundle.signed_pre_key().id(),
            bundle.signed_pre_key().key(),
            Signature{signature_bytes}
        },
        std::nullopt
    };
    KeyExchange alice_exchange{runtime, alice_keys};
    expect_error_code(
        [&] { (void) alice_exchange.initiate(tampered); },
        ErrorCode::InvalidSignature
    );
}

TEST(KeyExchange, SerializesAndValidatesInitiation)
{
    SodiumRuntime runtime;
    KeyStore alice_keys{runtime};
    KeyStore bob_keys{runtime};
    alice_keys.generate_identity();
    bob_keys.generate_identity();
    (void) bob_keys.rotate_signed_prekey();
    (void) bob_keys.generate_one_time_prekeys(1);

    KeyExchange alice_exchange{runtime, alice_keys};
    auto initiator_output = alice_exchange.initiate(bob_keys.local_bundle(1));
    const auto encoded = initiator_output.initiation().serialize();
    EXPECT_EQ(encoded.size(), 74U);

    const auto parsed = KeyExchangeInitiation::parse(encoded);
    EXPECT_EQ(parsed.signed_pre_key_id(), initiator_output.initiation().signed_pre_key_id());
    EXPECT_EQ(parsed.one_time_pre_key_id(), initiator_output.initiation().one_time_pre_key_id());
    EXPECT_EQ(
        parsed.initiator_identity_signing_key().bytes(),
        initiator_output.initiation().initiator_identity_signing_key().bytes()
    );
    EXPECT_EQ(
        parsed.initiator_ephemeral_key().bytes(),
        initiator_output.initiation().initiator_ephemeral_key().bytes()
    );

    auto bad_flag = encoded;
    bad_flag[69] = std::byte{2};
    expect_error_code(
        [&] { (void) KeyExchangeInitiation::parse(bad_flag); },
        ErrorCode::InvalidMessage
    );
    expect_error_code(
        [&] { (void) KeyExchangeInitiation::parse(std::span<const std::byte>{encoded}.first(10)); },
        ErrorCode::InvalidMessage
    );
}

TEST(CryptoError, ExposesCodeAndFormats)
{
    const CryptoError error{ErrorCode::InvalidKey, "bad key"};
    EXPECT_EQ(error.code(), ErrorCode::InvalidKey);
    EXPECT_EQ(std::string_view{error.what()}, "bad key");
    EXPECT_EQ(std::format("{}", ErrorCode::InvalidKey), "InvalidKey");
}

} // namespace

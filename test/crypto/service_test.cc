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

TEST(CryptoService, EstablishesSessionsAndExchangesMessages)
{
    SodiumRuntime runtime;
    RatchetConfig config{
        .max_skip = 16,
        .max_stored_skipped_keys = 16,
        .max_message_size = 8'192
    };
    KeyStore alice_keys{runtime};
    KeyStore bob_keys{runtime};
    alice_keys.generate_identity();
    bob_keys.generate_identity();
    (void) bob_keys.rotate_signed_prekey();
    (void) bob_keys.generate_one_time_prekeys(1);

    SessionStore alice_sessions{runtime, config};
    SessionStore bob_sessions{runtime, config};
    CryptoService alice_service{runtime, alice_keys, alice_sessions, config};
    CryptoService bob_service{runtime, bob_keys, bob_sessions, config};

    const PeerId alice_peer{"alice"};
    const PeerId bob_peer{"bob"};
    const auto bundle = bob_keys.local_bundle(1);
    auto outbound = alice_service.create_outbound_session(bob_peer, bundle);

    EXPECT_EQ(alice_sessions.find_for_peer(bob_peer), outbound.session_id());
    EXPECT_EQ(bob_sessions.find_for_peer(alice_peer), std::nullopt);

    const SessionId bob_session = bob_service.accept_inbound_session(
        alice_peer,
        outbound.initiation()
    );
    EXPECT_EQ(bob_sessions.find_for_peer(alice_peer), bob_session);
    EXPECT_EQ(bob_keys.available_one_time_prekeys(), 0U);

    const auto app_ad = bytes_of("service-ad");
    const auto from_alice = alice_service.encrypt(
        outbound.session_id(),
        bytes_of("hello bob"),
        app_ad
    );
    EXPECT_EQ(
        string_of(bob_service.decrypt(bob_session, from_alice, app_ad)),
        "hello bob"
    );

    const auto from_bob = bob_service.encrypt(
        bob_session,
        bytes_of("hello alice"),
        app_ad
    );
    EXPECT_EQ(
        string_of(alice_service.decrypt(outbound.session_id(), from_bob, app_ad)),
        "hello alice"
    );

    alice_service.reset_session(outbound.session_id());
    expect_error_code(
        [&] {
            (void) alice_service.encrypt(
                outbound.session_id(),
                bytes_of("after reset")
            );
        },
        ErrorCode::SessionNotFound
    );
}

TEST(SessionStore, EnforcesSessionLimitAndRejectsUnknownSessions)
{
    SodiumRuntime runtime;
    RatchetConfig config{
        .max_skip = 10,
        .max_stored_skipped_keys = 10,
        .max_message_size = 4'096
    };
    SessionStore store{runtime, config, 1};
    SecretKey shared_secret{runtime};
    X25519KeyPair responder_key{runtime};
    const auto ad = bytes_of("ad");

    auto ratchet = DoubleRatchet::initiator(
        runtime,
        config,
        std::move(shared_secret),
        responder_key.public_key(),
        ad
    );
    const auto first = store.insert(PeerId{"peer-one"}, std::move(ratchet));
    EXPECT_EQ(store.size(), 1U);
    EXPECT_EQ(store.find_for_peer(PeerId{"peer-one"}), first);

    auto second_ratchet = DoubleRatchet::initiator(
        runtime,
        config,
        SecretKey{runtime},
        responder_key.public_key(),
        ad
    );
    expect_error_code(
        [&] {
            (void) store.insert(PeerId{"peer-two"}, std::move(second_ratchet));
        },
        ErrorCode::SessionLimitReached
    );

    expect_error_code(
        [&] {
            (void) store.encrypt(SessionId{999}, bytes_of("missing"));
        },
        ErrorCode::SessionNotFound
    );
    // Existing session still encrypts after failed operations.
    const auto message = store.encrypt(first, bytes_of("still here"));
    EXPECT_GT(message.ciphertext().size(), 16U);
}

} // namespace

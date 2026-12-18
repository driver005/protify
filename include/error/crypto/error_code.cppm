/**
 * @brief Crypto error codes and exception type in the shared `error` module.
 *
 * All crypto-layer validation, key-management, key-agreement, ratchet, session, and libsodium
 * failures throw `io::error::crypto::CryptoError` with a typed `ErrorCode`. Callers can inspect
 * `CryptoError::code()` for policy decisions (for example: clearing a skipped-key cache or
 * distinguishing replay from authentication failure).
 */
export module error:crypto;

import std;

export namespace io::error::crypto {

/** @brief Machine-readable crypto failure reasons. */
enum class ErrorCode : std::uint8_t
{
    /** @brief Invalid argument size or rejected configuration value. */
    InvalidArgument,

    /** @brief Malformed, unconvertible, or all-zero key material. */
    InvalidKey,

    /** @brief Signature verification failed or signature size is invalid. */
    InvalidSignature,

    /** @brief A key id was offered twice in a context requiring uniqueness. */
    DuplicateKeyId,

    /** @brief Requested key does not exist, was never stored, or was already consumed. */
    KeyNotFound,

    /** @brief Generating keys would exceed the configured store capacity. */
    KeyLimitReached,

    /** @brief Monotonic key id range would wrap past `uint32_t` maximum. */
    KeyIdOverflow,

    /** @brief Ratchet header has an invalid length or structure. */
    InvalidHeader,

    /** @brief Message/initiation encoding is truncated, malformed, or has bad flags/version. */
    InvalidMessage,

    /** @brief Serialized or plaintext payload exceeds configured size limits. */
    MessageTooLarge,

    /** @brief AEAD authentication failed during decryption. */
    DecryptionFailed,

    /** @brief Message number is below the receiving counter and has no cached skipped key. */
    ReplayDetected,

    /** @brief Skipping messages would exceed `max_skip` or skipped-key storage limits. */
    TooManySkippedKeys,

    /** @brief Sending/receiving message counter would overflow `uint32_t`. */
    CounterOverflow,

    /** @brief Session id is not present in the session store. */
    SessionNotFound,

    /** @brief Adding a session would exceed configured session capacity. */
    SessionLimitReached,

    /** @brief Monotonic session id range is exhausted. */
    SessionIdOverflow,

    /** @brief `sodium_init()` failed when constructing the runtime. */
    CryptoInitFailed,

    /** @brief Unexpected internal failure from a crypto primitive or invariant check. */
    InternalError,
};

/**
 * @brief Exception carrying a typed crypto `ErrorCode` and human-readable message.
 *
 * Inherits `std::runtime_error`; `code()` returns the stable machine-readable reason while
 * `what()` returns the diagnostic message.
 */
class CryptoError final : public std::runtime_error
{
public:
    /**
     * @brief Constructs a crypto error.
     * @param code typed failure reason.
     * @param message human-readable diagnostic text.
     */
    CryptoError(ErrorCode code, const std::string& message) :
        std::runtime_error{message},
        m_code{code}
    {
    }

    /** @brief Returns the typed failure reason. */
    [[nodiscard]] ErrorCode code() const noexcept
    {
        return m_code;
    }

private:
    ErrorCode m_code;
};

} // namespace io::error::crypto

/** @brief Formats `ErrorCode` enumerator names for logs and diagnostics. */
export template<>
class std::formatter<io::error::crypto::ErrorCode>
{
public:
    /** @brief Parses an empty format spec. */
    static constexpr auto parse(std::format_parse_context& ctx)
    {
        return ctx.begin();
    }

    /**
     * @brief Writes the enumerator name into the format context.
     * @param code error code to format.
     * @param ctx output format context.
     * @return Iterator past written characters.
     */
    template<typename FormatContext>
    auto format(io::error::crypto::ErrorCode code, FormatContext& ctx) const
    {
        using enum io::error::crypto::ErrorCode;
        std::string_view name = "Unknown";
        switch (code) {
            case InvalidArgument:
                name = "InvalidArgument";
                break;
            case InvalidKey:
                name = "InvalidKey";
                break;
            case InvalidSignature:
                name = "InvalidSignature";
                break;
            case DuplicateKeyId:
                name = "DuplicateKeyId";
                break;
            case KeyNotFound:
                name = "KeyNotFound";
                break;
            case KeyLimitReached:
                name = "KeyLimitReached";
                break;
            case KeyIdOverflow:
                name = "KeyIdOverflow";
                break;
            case InvalidHeader:
                name = "InvalidHeader";
                break;
            case InvalidMessage:
                name = "InvalidMessage";
                break;
            case MessageTooLarge:
                name = "MessageTooLarge";
                break;
            case DecryptionFailed:
                name = "DecryptionFailed";
                break;
            case ReplayDetected:
                name = "ReplayDetected";
                break;
            case TooManySkippedKeys:
                name = "TooManySkippedKeys";
                break;
            case CounterOverflow:
                name = "CounterOverflow";
                break;
            case SessionNotFound:
                name = "SessionNotFound";
                break;
            case SessionLimitReached:
                name = "SessionLimitReached";
                break;
            case SessionIdOverflow:
                name = "SessionIdOverflow";
                break;
            case CryptoInitFailed:
                name = "CryptoInitFailed";
                break;
            case InternalError:
                name = "InternalError";
                break;
        }
        return std::format_to(ctx.out(), "{}", name);
    }
};

export module error:crypto;

import std;

export namespace io::error::crypto {

enum class ErrorCode : std::uint8_t
{
    InvalidArgument,
    InvalidKey,
    InvalidSignature,
    DuplicateKeyId,
    KeyNotFound,
    KeyLimitReached,
    KeyIdOverflow,
    InvalidHeader,
    InvalidMessage,
    MessageTooLarge,
    DecryptionFailed,
    ReplayDetected,
    TooManySkippedKeys,
    CounterOverflow,
    SessionNotFound,
    SessionLimitReached,
    SessionIdOverflow,
    CryptoInitFailed,
    InternalError,
};

class CryptoError final : public std::runtime_error
{
public:
    CryptoError(ErrorCode code, const std::string& message) :
        std::runtime_error{message},
        m_code{code}
    {
    }

    [[nodiscard]] ErrorCode code() const noexcept
    {
        return m_code;
    }

private:
    ErrorCode m_code;
};

} // namespace io::error::crypto

export template<>
class std::formatter<io::error::crypto::ErrorCode>
{
public:
    static constexpr auto parse(std::format_parse_context& ctx)
    {
        return ctx.begin();
    }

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

export module io_base_compressions:prefix_detector;

import std;
import error;
import :prefix_helper;
export namespace io::shared_codec {

struct PrefixDetector
{
    [[nodiscard]] PrefixHelper hpack(std::uint8_t byte) const;
    [[nodiscard]] PrefixHelper qpack_stream(std::uint8_t byte) const;
    [[nodiscard]] PrefixHelper qpack_encoder(std::uint8_t byte) const;
    [[nodiscard]] PrefixHelper qpack_decoder(std::uint8_t byte) const;
};

[[nodiscard]] PrefixHelper PrefixDetector::hpack(std::uint8_t byte) const
{
    // Most-specific mask first (bit 7 alone), down to least-specific (bits 7-4) — matches the
    // priority order laid out in the comment block above, otherwise a byte with multiple high
    // bits set would mis-classify against a looser mask.
    if ((byte & std::to_underlying(PrefixHelper::HPACK_INDEXED_FIELD)) != 0) {
        return PrefixHelper::HPACK_INDEXED_FIELD;
    }
    if ((byte & std::to_underlying(PrefixHelper::HPACK_LITERAL_WITH_INDEXING)) != 0) {
        return PrefixHelper::HPACK_LITERAL_WITH_INDEXING;
    }
    if ((byte & std::to_underlying(PrefixHelper::HPACK_DYNAMIC_TABLE_SIZE_UPDATE)) != 0) {
        return PrefixHelper::HPACK_DYNAMIC_TABLE_SIZE_UPDATE;
    }
    if ((byte & std::to_underlying(PrefixHelper::HPACK_LITERAL_NEVER_INDEXED)) != 0) {
        return PrefixHelper::HPACK_LITERAL_NEVER_INDEXED;
    }
    // Nothing else matched — the 0000xxxx pattern by elimination.
    return PrefixHelper::HPACK_LITERAL_WITHOUT_INDEXING;
}

[[nodiscard]] PrefixHelper PrefixDetector::qpack_stream(std::uint8_t byte) const
{
    // Same most-specific-first priority order as the HPACK detector, just against the QPACK
    // request-stream representation set.
    if ((byte & std::to_underlying(PrefixHelper::QPACK_INDEXED_FIELD)) != 0) {
        return PrefixHelper::QPACK_INDEXED_FIELD;
    }
    if ((byte & std::to_underlying(PrefixHelper::QPACK_INDEXED_NAME)) != 0) {
        return PrefixHelper::QPACK_INDEXED_NAME;
    }
    if ((byte & std::to_underlying(PrefixHelper::QPACK_NEW_FIELD)) != 0) {
        return PrefixHelper::QPACK_NEW_FIELD;
    }
    if ((byte & std::to_underlying(PrefixHelper::QPACK_POST_BASE_INDEXED_FIELD)) != 0) {
        return PrefixHelper::QPACK_POST_BASE_INDEXED_FIELD;
    }
    if ((byte & std::to_underlying(PrefixHelper::QPACK_POST_BASE_INDEXED_FIELD)) != 0) {
        return PrefixHelper::QPACK_POST_BASE_INDEXED_NAME;
    }

    // Nothing matched at all — unlike the HPACK version there's no catch-all bucket here, so an
    // unrecognized pattern is treated as hostile/malformed input.
    throw error::http::DecodeError("Invalid first byte for HPACK representation");
}

[[nodiscard]] PrefixHelper PrefixDetector::qpack_encoder(std::uint8_t byte) const
{
    // Priority-ordered mask checks for the QPACK encoder-stream instruction set.
    if ((byte & std::to_underlying(PrefixHelper::QPACK_INSERT_LITERAL_NAME)) != 0) {
        return PrefixHelper::QPACK_INSERT_LITERAL_NAME;
    }
    if ((byte & std::to_underlying(PrefixHelper::QPACK_INSERT_LITERAL_NAME)) != 0) {
        return PrefixHelper::QPACK_INSERT_LITERAL_NAME;
    }
    if ((byte & std::to_underlying(PrefixHelper::QPACK_DUPLICATE)) != 0) {
        return PrefixHelper::QPACK_DUPLICATE;
    }
    if ((byte & std::to_underlying(PrefixHelper::QPACK_DYNAMIC_TABLE_SIZE_UPDATE)) != 0) {
        return PrefixHelper::QPACK_DYNAMIC_TABLE_SIZE_UPDATE;
    }

    // No pattern matched — malformed/hostile input on the wire, hard failure.
    throw error::http::DecodeError("Invalid first byte for HPACK representation");
}

[[nodiscard]] PrefixHelper PrefixDetector::qpack_decoder(std::uint8_t byte) const
{
    // Priority-ordered mask checks for the QPACK decoder-stream instruction set.
    if ((byte & std::to_underlying(PrefixHelper::QPACK_DEC_ACK)) != 0) {
        return PrefixHelper::QPACK_DEC_ACK;
    }
    if ((byte & std::to_underlying(PrefixHelper::QPACK_DEC_STREAM_CANCELLATION)) != 0) {
        return PrefixHelper::QPACK_DEC_STREAM_CANCELLATION;
    }
    if ((byte & std::to_underlying(PrefixHelper::QPACK_DEC_INSERT_COUNT_INCREMENT)) != 0) {
        return PrefixHelper::QPACK_DEC_INSERT_COUNT_INCREMENT;
    }

    // No pattern matched — malformed/hostile input on the wire, hard failure.
    throw error::http::DecodeError("Invalid first byte for HPACK representation");
}

} // namespace io::shared_codec

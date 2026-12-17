module;
#include <cassert>
#include <iterator>
#include <print>
#include <ranges>
export module io_base_compressions:hpack_codec;

export import :hpack_types;
export import :hpack_table;

import interfaces;
import :shared;
import :shared_endian;
import interfaces;


import :hpack_encoder;
import :hpack_table_size_update_adaptor;
import :hpack_decoder_adapter;
export namespace io::codec::hpack {

template<std::unsigned_integral UInt = std::uint32_t, int Width = 4>
    requires shared_codec::DecodeWidth<Width>
class Hpack
{
public:
    /**
     * @brief Builds the codec facade with separate send and receive tables.
     * @param decoding_table table used for inbound headers.
     * @param encoding_table table used for outbound headers.
     * @param req sink for inbound headers on a server.
     * @param res response whose headers get encoded, and client-side inbound sink.
     * @param is_server true decodes inbound headers into `req`.
     * @param use_huffman true Huffman-codes encoded string literals.
     */
    explicit Hpack(
        HPackTable& decoding_table,
        HPackTable& encoding_table,
        interfaces::io::IRequest& req,
        interfaces::io::IResponse& res,
        bool is_server,
        bool use_huffman = true
    ) noexcept :
        m_encoding_table{encoding_table},
        m_decoding_table{decoding_table},
        m_request{req},
        m_response{res},
        m_is_server{is_server},
        m_use_huffman{use_huffman}
    {
    }

    /**
     * @brief Builds an encoder over the response's current headers.
     * @tparam R unused, kept for symmetry with `decode()`.
     * @param on_flush callback receiving encoded bytes on flush.
     * @param use_auto_policy true derives indexing policy per header name.
     * @return a configured encoder, ready to invoke.
     */
    template<std::ranges::range R>
    [[nodiscard]] auto
    encode(HpackEncoder<UInt, Width>::FlushCallback&& on_flush, bool use_auto_policy = true)
    {
        return HpackEncoder<UInt, Width>{
            m_encoding_table,
            m_response.get().get_headers(),
            std::move(on_flush),
            use_auto_policy,
            m_use_huffman,
        };
    }

    /**
     * @brief Decodes a block into the role's sink: request on server, response on client.
     * @tparam R viewable range of `std::byte`.
     * @param data encoded bytes to decode.
     * @return total bytes consumed.
     * @throws error::http::DecodeError on an unknown representation byte.
     */
    template<std::ranges::viewable_range R>
        requires std::same_as<std::ranges::range_value_t<R>, std::byte>
    [[nodiscard]] std::size_t decode(R&& data)
    {
        if (m_is_server) {
            return std::views::all(std::forward<R>(data)) |
                   HpackDecoderAdapter<UInt, Width, interfaces::io::IRequest>{
                       m_decoding_table,
                       m_request
                   };
        }
        return std::views::all(std::forward<R>(data)) |
               HpackDecoderAdapter<UInt, Width, interfaces::io::IResponse>{
                   m_decoding_table,
                   m_response
               };
    }

    /**
     * @brief Decodes a block into a caller-supplied request.
     * @tparam R viewable range of `std::byte`.
     * @param target request receiving the decoded fields.
     * @param data encoded bytes to decode.
     * @return total bytes consumed.
     * @throws error::http::DecodeError on an unknown representation byte.
     */
    template<std::ranges::viewable_range R>
        requires std::same_as<std::ranges::range_value_t<R>, std::byte>
    [[nodiscard]] std::size_t decode_into(interfaces::io::IRequest& target, R&& data)
    {
        return std::views::all(std::forward<R>(data)) |
               HpackDecoderAdapter<UInt, Width>{m_decoding_table, target};
    }

    /**
     * @brief Resizes the encoding table and emits the size update bytes.
     * @param size new max size in bytes.
     * @return lazy range of encoded bytes.
     */
    [[nodiscard]] auto encode_table_size_update(UInt size)
    {
        return size | HpackTableSizeUpdateAdaptor<UInt>{m_encoding_table};
    }

private:
    std::reference_wrapper<HPackTable> m_encoding_table;
    std::reference_wrapper<HPackTable> m_decoding_table;
    std::reference_wrapper<interfaces::io::IRequest> m_request;
    std::reference_wrapper<interfaces::io::IResponse> m_response;
    bool m_is_server;
    bool m_use_huffman;
};

} // namespace io::codec::hpack

module;
#include <cassert>
#include <ranges>
export module io_layer_http2:response;

import std;
import io_types;
import hashmap;
import shared;
import interfaces;
import io_base_compressions;
import io_buffering;
import interfaces;
import :frame;

export namespace io::layer::http2 {

class HttpResponse : public interfaces::io::IResponse
{
public:
    /**
     * @brief Builds a response for `stream_id`; static-header slots all start null.
     * @param stream_id the stream this response rides on, forwarded to `IResponse`.
     */
    explicit HttpResponse(std::uint32_t stream_id) :
        interfaces::io::IResponse{stream_id},
        m_static_headers{}
    {
    }

    /**
     * @brief Deleted: copying a swiss hashmap plus shared header slots is a mess; move instead.
     */
    HttpResponse(const HttpResponse&) = delete;
    /**
     * @brief Deleted, same reasoning as the copy ctor.
     */
    HttpResponse& operator=(const HttpResponse&) = delete;
    /**
     * @brief Defaulted move ctor: cheap relocation, no deep header copies.
     */
    constexpr HttpResponse(HttpResponse&&) noexcept = default;
    /**
     * @brief Defaulted move assign, matching the move ctor.
     */
    constexpr HttpResponse& operator=(HttpResponse&&) noexcept = default;
    /**
     * @brief Defaulted dtor; `IResponse`'s virtual dtor does the actual cleanup.
     */
    ~HttpResponse() override = default;

    /**
     * @brief Sets a header: known tokens go static, COOKIE concatenates, the rest go dynamic.
     * @warning Unknown name plus empty `value` hits `token_opt.value()` empty: uncaught throw.
     * @param name_or_token the header name, or its interned token.
     * @param value the header value.
     * @throws std::invalid_argument if given an empty string name, or `Token::NONE`.
     * @throws std::bad_optional_access if given an unknown name with an empty value.
     */
    void set_header(
        std::variant<std::string_view, interfaces::io::types::Token> name_or_token,
        std::string_view value
    ) & override
    {
        std::visit(
            [this, value](auto&& name)
            {
                using T = std::decay_t<decltype(name)>;

                // String-name overload — has to tokenize before it knows where to store this.
                if constexpr (std::is_same_v<T, std::string_view>) {
                    if (name.empty()) {
                        throw std::invalid_argument("Header name cannot be empty");
                    }

                    // No matching token — lands in the dynamic hashmap (see class-level warning
                    // for the empty-value edge case here).
                    auto token_opt = interfaces::io::types::TokenCodec::lookup(name);
                    if (!token_opt.has_value()) {
                        if (!value.empty()) {
                            if (auto existing_opt = m_headers.find(name);
                                existing_opt.has_value()) {
                                const auto& existing = *existing_opt;
                                existing->set_value(
                                    existing->get_value() + interfaces::consts::VALUE_SEPARATOR +
                                    std::string(value)
                                );
                            }
                            return;
                        }
                        m_headers.insert(
                            name,
                            std::make_shared<interfaces::io::HeaderField<false>>(name, value)
                        );
                    }

                    auto token = token_opt.value();

                    // COOKIE concatenates onto the existing value instead of overwriting it;
                    // every other known token just recurses into the token overload below.
                    if (token == interfaces::io::types::Token::COOKIE) {
                        const auto IDX = std::to_underlying(interfaces::io::types::Token::COOKIE);
                        if (m_static_headers[IDX] ==
                            nullptr) { // FIXME(clang-tidy): unchecked operator[], consider .at()
                            m_static_headers[IDX] = // FIXME(clang-tidy): unchecked operator[],
                                                    // consider .at()
                                std::make_shared<interfaces::io::HeaderField<true>>(
                                    interfaces::io::types::Token::COOKIE,
                                    std::string(value)
                                );
                        } else if (!value.empty()) {
                            m_static_headers[IDX]->set_value(
                                m_static_headers[IDX]->get_value() + // FIXME(clang-tidy): unchecked
                                                                     // operator[], consider .at()
                                interfaces::consts::COOKIE_SEPARATOR + std::string(value)
                            );
                        }
                    } else {
                        set_header(token, value);
                    }

                } else if constexpr (std::is_same_v<T, interfaces::io::types::Token>) {
                    // Token overload — direct write into the static-header array slot.
                    if (name == interfaces::io::types::Token::NONE) {
                        throw std::invalid_argument("interfaces::io::types::Token cannot be None");
                    }

                    m_static_headers[std::to_underlying(name)] = // FIXME(clang-tidy): unchecked
                                                                 // operator[], consider .at();
                                                                 // non-constant array index
                        std::make_shared<interfaces::io::HeaderField<true>>(
                            name,
                            std::string(value)
                        );
                }
            },
            name_or_token
        );
    }

    /**
     * @brief Removes a header: known tokens null their static slot, the rest erase from the map.
     * @param name_or_token the header name (or token) to remove.
     */
    void remove_header(
        std::variant<std::string_view, interfaces::io::types::Token> name_or_token
    ) & override
    {
        std::visit(
            [&](const auto& name)
            {
                using T = std::decay_t<decltype(name)>;
                // Direct token — clear its static slot.
                if constexpr (std::is_same_v<T, interfaces::io::types::Token>) {
                    m_static_headers[std::to_underlying(name)] =
                        nullptr; // FIXME(clang-tidy): unchecked operator[], consider .at();
                                 // non-constant array index
                } else {
                    // String name — resolve to a static slot if possible, else erase dynamically.
                    auto token_opt = interfaces::io::types::TokenCodec::lookup(name);
                    if (token_opt.has_value()) {
                        m_static_headers[std::to_underlying(token_opt.value())] =
                            nullptr; // FIXME(clang-tidy): unchecked operator[], consider .at();
                                     // non-constant array index
                    } else {
                        m_headers.erase(name);
                    }
                }
            },
            name_or_token
        );
    }

    /**
     * @brief Sets the STATUS pseudo-header from a status enum.
     * @param status the status to set.
     */
    void set_status(interfaces::io::types::Status status) & override
    {
        set_header(
            interfaces::io::types::Token::STATUS,
            std::to_string(interfaces::io::types::StatusInfo::code(status))
        );
    }

    /**
     * @brief Flattens every non-null static header plus the dynamic map into one vector.
     * @return every header currently set, static ones first then dynamic.
     */
    [[nodiscard]] std::vector<interfaces::io::HeaderEntry> get_headers() const noexcept override
    {
        std::vector<interfaces::io::HeaderEntry> result;
        // Static slots first, skipping the ones that were never set.
        for (const auto& field: m_static_headers) {
            if (field != nullptr) {
                result.emplace_back(field);
            }
        }
        // Dynamic headers appended after, bet.
        for (const auto& entry: m_headers) {
            result.emplace_back(entry.value());
        }
        return result;
    }

    /**
     * @brief Estimates the full on-wire size: header frames, data frames, and payload.
     * @note HTTP/2-specific, not part of `IResponse`; mirrors `HttpRequest::get_size()`.
     * @note An empty body still counts 9 bytes for the mandatory END_STREAM DATA frame.
     * @param max_frame_payload local SETTINGS_MAX_FRAME_SIZE, used to count frame splits.
     * @return the estimated total wire size in bytes.
     */
    [[nodiscard]] std::size_t get_size(const std::size_t& max_frame_payload) const noexcept
    {
        std::size_t total = 0;

        // Total up every set static header field.
        std::size_t header_block = std::ranges::fold_left(
            m_static_headers | std::views::filter(
                                   [](const auto& field) noexcept
                                   {
                                       return field != nullptr;
                                   }
                               ),
            std::size_t{0},
            [](std::size_t acc, const auto& field) noexcept
            {
                return acc + field->size();
            }
        );

        // TODO: add ranges support to my swiss hashmap
        //  header_block = std::ranges::fold_left(m_headers, header_block, [](std::size_t acc, const
        //  auto &entry) noexcept {
        //      return acc + entry.value()->size();
        //  });
        // Fold in the dynamic headers onto the same running total.
        for (const auto& entry: m_headers) {
            header_block += entry.value()->size();
        }

        // At least 1 header frame even for an empty block, plus each frame's 9-byte overhead.
        std::size_t num_header_frames =
            (header_block == 0) ? 1 : (header_block + max_frame_payload - 1) / max_frame_payload;

        total += (num_header_frames * 9) + header_block;

        // --- DATA frames ---
        const std::size_t BODY_SIZE = m_body.size();

        // Non-empty body chunks the normal way; an empty body still costs one 9-byte DATA
        // frame carrying END_STREAM.
        if (BODY_SIZE > 0) {
            std::size_t num_data_frames = (BODY_SIZE + max_frame_payload - 1) / max_frame_payload;
            total += (num_data_frames * 9) + BODY_SIZE;
        } else {
            total += 9; // empty DATA frame with END_STREAM
        }

        return total;
    }

    /**
     * @brief Adopts `body` into a `BufferNode` and installs it as the body chain.
     * @note An empty `body` leaves `m_body` untouched, matching the writer's check.
     * @param body the bytes to install as the response body.
     */
    void set_body(std::vector<std::byte> body) & noexcept override
    {
        if (body.empty()) {
            return;
        }
        // NOLINTNEXTLINE(cppcoreguidelines-owning-memory) — ref-counted acquire()/release() owns
        // it.
        auto* node = new ::io::buffering::BufferNode{std::move(body)};
        m_body.push_back(node, 0, node->get_written());
    }

    /**
     * @brief Mutable body access.
     * @return a mutable `BufferView` over the body bytes.
     */
    [[nodiscard]] ::io::buffering::BufferView& get_body() noexcept override
    {
        return m_body;
    }

    /**
     * @brief Read-only body access.
     * @return a read-only `BufferView` over the body bytes.
     */
    [[nodiscard]] const ::io::buffering::BufferView& get_body() const noexcept override
    {
        return m_body;
    }

    /**
     * @brief Parses the STATUS header back into the enum.
     * @note Without this override, read-side callers hit the base class's `std::abort()`.
     * @return the parsed status, or a zero-valued `Status` when the header is missing.
     */
    [[nodiscard]] interfaces::io::types::Status get_status() const noexcept override
    {
        const std::string_view VALUE = find_static(interfaces::io::types::Token::STATUS);
        std::uint16_t code = 0;
        const auto [END, ERROR] = std::from_chars(VALUE.data(), VALUE.data() + VALUE.size(), code);
        if (ERROR != std::errc{} || END == VALUE.data()) {
            return interfaces::io::types::Status{};
        }
        return static_cast<interfaces::io::types::Status>(code);
    }

    /**
     * @brief Always empty: HTTP/2 carries no reason phrase on the wire.
     * @return an empty view.
     */
    [[nodiscard]] std::string_view get_status_text() const noexcept override
    {
        return {};
    }

    /// @brief Returns the Content-Type header, empty when unset.
    [[nodiscard]] std::string_view get_content_type() const noexcept override
    {
        return find_static(interfaces::io::types::Token::CONTENT_TYPE);
    }

    /// @brief Returns the current body byte count, not the Content-Length header.
    [[nodiscard]] std::size_t get_content_length() const noexcept override
    {
        return static_cast<std::size_t>(m_body.size());
    }

    /// @brief Returns the Location header, empty when unset.
    [[nodiscard]] std::string_view get_location() const noexcept override
    {
        return find_static(interfaces::io::types::Token::LOCATION);
    }

    /// @brief Returns the ETag header, empty when unset.
    [[nodiscard]] std::string_view get_etag() const noexcept override
    {
        return find_static(interfaces::io::types::Token::E_TAG);
    }

    /// @brief Returns the Date header, empty when unset.
    [[nodiscard]] std::string_view get_date() const noexcept override
    {
        return find_static(interfaces::io::types::Token::DATE);
    }

    /// @brief Returns the Server header, empty when unset.
    [[nodiscard]] std::string_view get_server() const noexcept override
    {
        return find_static(interfaces::io::types::Token::SERVER);
    }

    /// @brief Returns the Cache-Control header, empty when unset.
    [[nodiscard]] std::string_view get_cache_control() const noexcept override
    {
        return find_static(interfaces::io::types::Token::CACHE_CONTROL);
    }

    /// @brief Returns the Last-Modified header, empty when unset.
    [[nodiscard]] std::string_view get_last_modified() const noexcept override
    {
        return find_static(interfaces::io::types::Token::LAST_MODIFIED);
    }

    /// @brief Scans the dynamic header map for every Set-Cookie entry.
    [[nodiscard]] std::vector<interfaces::io::HeaderEntry> get_set_cookies() const noexcept override
    {
        std::vector<interfaces::io::HeaderEntry> result;
        for (const auto& entry: m_headers) {
            if (entry.value()->get_name() == "set-cookie") {
                result.emplace_back(entry.value());
            }
        }
        return result;
    }

    /**
     * @brief Always true: HTTP/2 connections are persistent by construction.
     * @return always true.
     */
    [[nodiscard]] bool is_keep_alive() const noexcept override
    {
        return true;
    }

    /// @brief 1xx range check.
    [[nodiscard]] bool is_informational() const noexcept override
    {
        return in_status_range(100, 199);
    }

    /// @brief 2xx range check.
    [[nodiscard]] bool is_success() const noexcept override
    {
        return in_status_range(200, 299);
    }

    /// @brief 3xx range check.
    [[nodiscard]] bool is_redirection() const noexcept override
    {
        return in_status_range(300, 399);
    }

    /// @brief 4xx range check.
    [[nodiscard]] bool is_client_error() const noexcept override
    {
        return in_status_range(400, 499);
    }

    /// @brief 5xx range check.
    [[nodiscard]] bool is_server_error() const noexcept override
    {
        return in_status_range(500, 599);
    }

private:
    /// @brief Numeric status code, 0 when unset.
    [[nodiscard]] std::uint16_t numeric_status() const noexcept
    {
        return interfaces::io::types::StatusInfo::code(get_status());
    }

    /// @brief Whether the numeric status falls inside `[low, high]`.
    [[nodiscard]] bool in_status_range(std::uint16_t low, std::uint16_t high) const noexcept
    {
        const auto CODE = numeric_status();
        return CODE >= low && CODE <= high;
    }

    /// @brief Reads a static header slot, empty view when unset.
    [[nodiscard]] std::string_view
    find_static(const interfaces::io::types::Token& token) const noexcept
    {
        const auto& field =
            m_static_headers[std::to_underlying(token)]; // FIXME(clang-tidy): unchecked operator[],
                                                         // consider .at(); non-constant array index
        return field ? std::string_view{field->get_value()} : std::string_view{};
    }

    /**
     * @brief Looks up a static header slot by token, bypassing string-name tokenization.
     * @param token the token to look up.
     * @return the header field shared_ptr for that slot, or `nullptr` if unset.
     */
    std::shared_ptr<interfaces::io::HeaderField<true>>
    get_static(const interfaces::io::types::Token& token)
    {
        return m_static_headers[std::to_underlying(
            token
        )]; // FIXME(clang-tidy): unchecked operator[], consider .at(); non-constant array index
    }

    // TODO: make length a constant
    std::array<
        std::shared_ptr<interfaces::io::HeaderField<true>>,
        std::to_underlying(interfaces::io::types::Token::X_XSS_PROTECTION) + 1>
        m_static_headers{};
    hashmap::swiss::
        SwissHashMap<std::string_view, std::shared_ptr<interfaces::io::HeaderField<false>>>
            m_headers;
    ::io::buffering::BufferView m_body;
};

class WriteHttpResponseAdaptor : public std::ranges::range_adaptor_closure<WriteHttpResponseAdaptor>
{
public:
    /**
     * @brief Stores the response, HPACK table, and frame-chunking config to encode with.
     * @warning All references; the caller must outlive this adaptor.
     * @param res the response to encode.
     * @param table the HPACK dynamic table to encode header field references against.
     * @param max_frame_size the slice size for header block and body payload chunks.
     * @param flags base flags applied to the DATA frame(s) when the body is non-empty.
     */
    explicit constexpr WriteHttpResponseAdaptor(
        HttpResponse& res,
        codec::hpack::HPackTable& table,
        std::size_t max_frame_size,
        std::uint8_t flags = 0
    ) :
        m_res{res},
        m_table{table},
        m_max_frame_size{max_frame_size},
        m_flags{flags}
    {
    }

    /**
     * @brief Encodes the response onto `output`: HPACK headers, then body frames.
     * @warning Same flush shape as the request side: first flush HEADERS, later ones CONTINUATION.
     * @note Declared `auto` but never returns — resolves to `void`; work happens in place.
     * @tparam R a viewable range this appends the encoded response bytes onto.
     * @param output the range to append the encoded response onto — mutated in place.
     */
    // FIXME(clang-tidy): cppcoreguidelines-missing-std-forward — `output` is mutated in place via
    // append_range() throughout this function, never forwarded on to another function, so
    // std::forward would be a no-op here.
    template<std::ranges::viewable_range R>
    auto operator()(R&& output) const
    { // NOLINT(cppcoreguidelines-missing-std-forward) — signature must match every override for
      // virtual dispatch
        const auto STREAM_ID = m_res.get().get_stream_id();
        auto header_entries = m_res.get().get_headers();

        // First encoder flush emits HEADERS, every one after that flips to CONTINUATION.
        bool first_frame = true;

        // Run the headers through HPACK — the encoder decides chunk boundaries and calls back
        // once per chunk, each callback writing that chunk's frame header + bytes straight
        // onto output.
        codec::hpack::HpackEncoder<std::uint32_t>{
            m_table.get(),
            std::span<const interfaces::io::HeaderEntry>(header_entries),
            m_max_frame_size,
            [&](std::span<const std::byte> data, codec::hpack::HpackFlushReason reason)
            {
                const auto TYPE =
                    first_frame ? types::FrameType::HEADERS : types::FrameType::CONTINUATION;
                // Only the last chunk gets END_HEADERS — the encoder signals that via `reason`.
                const std::uint8_t FLAGS =
                    (reason == codec::hpack::HpackFlushReason::END)
                        ? static_cast<std::uint8_t>(types::Flags::END_HEADERS)
                        : std::uint8_t{0};
                output.append_range(
                    std::views::empty<std::byte> | FrameHeaderClosureAdaptor{
                                                       static_cast<std::uint32_t>(data.size()),
                                                       TYPE,
                                                       FLAGS,
                                                       STREAM_ID
                                                   }
                );
                output.append_range(data);
                first_frame = false;
            }
        }();

        // Empty body still needs to close the stream — one empty DATA frame with END_STREAM
        // instead of skipping DATA altogether.
        if (m_res.get().get_body().empty()) {
            std::uint8_t data_flags = m_flags | types::Flags::END_STREAM;

            auto frame = FrameBuilder<types::FrameRole::SENDER>{}
                             .add_type(types::FrameType::DATA)
                             .add_flags(data_flags)
                             .add_stream_id(STREAM_ID)
                             .build();

            output.append_range(
                std::views::empty<std::byte> |
                WriteFrameBuilderAdaptor{std::move(frame), m_max_frame_size}
            );
        } else {
            // Real body — hand off to WriteFrameClosureAdapter for chunking + END_STREAM on
            // the last DATA frame.
            output.append_range(
                m_res.get().get_body() | WriteFrameClosureAdapter{
                                             STREAM_ID,
                                             types::FrameType::DATA,
                                             m_flags,
                                             m_max_frame_size
                                         }
            );
        }
    }

    std::reference_wrapper<HttpResponse> m_res;
    std::reference_wrapper<codec::hpack::HPackTable> m_table;
    std::size_t m_max_frame_size;
    std::uint8_t m_flags;
};

} // namespace io::layer::http2

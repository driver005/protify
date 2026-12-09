export module interfaces:io_response;

import std;
import io_buffering;
import :io_header;
import :io_types;

export namespace interfaces::io {

// CRTP base for protocol-agnostic responses (HTTP/1–3, gRPC, WebSocket, …).
// All mutators return Derived& for builder chaining.
class IResponse
{
public:
    /**
     * @brief Builds a response on `stream_id`, nothing else set yet.
     * @param stream_id the stream this response rides on.
     */
    IResponse(std::uint32_t stream_id) :
        m_stream_id{stream_id}
    {
    }

    /**
     * @brief Default ctor: stream id 0.
     */
    IResponse() :
        IResponse{0} {};

    /**
     * @brief Defaulted copy; no owned resources.
     */
    IResponse(const IResponse&) = default;
    /**
     * @brief Defaulted copy assignment.
     */
    IResponse& operator=(const IResponse&) = default;
    /**
     * @brief Defaulted move, nothing to hand-manage.
     */
    IResponse(IResponse&&) = default;
    /**
     * @brief Defaulted move assignment.
     */
    IResponse& operator=(IResponse&&) = default;

    /**
     * @brief Defaulted virtual dtor; derived responses clean up through the base pointer.
     */
    virtual ~IResponse() = default;

    /**
     * @brief Builds a fresh 200 OK response.
     * @param stream_id the stream id to tag the new response with.
     * @return a heap-allocated response with OK already set.
     */
    [[nodiscard]] static std::unique_ptr<IResponse> ok(std::uint32_t stream_id)
    {
        auto res = std::make_unique<IResponse>(stream_id);
        std::move(*res).with_status(types::Status::OK);
        return res;
    }

    /**
     * @brief Builds a fresh 201 Created response.
     * @param stream_id the stream id to tag the new response with.
     * @return a heap-allocated response with CREATED already set.
     */
    [[nodiscard]] static std::unique_ptr<IResponse> created(std::uint32_t stream_id)
    {
        auto res = std::make_unique<IResponse>(stream_id);
        std::move(*res).with_status(types::Status::CREATED);
        return res;
    }

    /**
     * @brief Builds a fresh 204 No Content response.
     * @param stream_id the stream id to tag the new response with.
     * @return a heap-allocated response with NO_CONTENT already set.
     */
    [[nodiscard]] static std::unique_ptr<IResponse> no_content(std::uint32_t stream_id)
    {
        auto res = std::make_unique<IResponse>(stream_id);
        std::move(*res).with_status(types::Status::NO_CONTENT);
        return res;
    }

    /**
     * @brief Builds a fresh 400 Bad Request response.
     * @param stream_id the stream id to tag the new response with.
     * @return a heap-allocated response with BAD_REQUEST already set.
     */
    [[nodiscard]] static std::unique_ptr<IResponse> bad_request(std::uint32_t stream_id)
    {
        auto res = std::make_unique<IResponse>(stream_id);
        std::move(*res).with_status(types::Status::BAD_REQUEST);
        return res;
    }

    /**
     * @brief Builds a fresh 404 Not Found response.
     * @param stream_id the stream id to tag the new response with.
     * @return a heap-allocated response with NOT_FOUND already set.
     */
    [[nodiscard]] static std::unique_ptr<IResponse> not_found(std::uint32_t stream_id)
    {
        auto res = std::make_unique<IResponse>(stream_id);
        std::move(*res).with_status(types::Status::NOT_FOUND);
        return res;
    }

    /**
     * @brief Builds a fresh 500 Internal Server Error response.
     * @param stream_id the stream id to tag the new response with.
     * @return a heap-allocated response with INTERNAL_SERVER_ERROR already set.
     */
    [[nodiscard]] static std::unique_ptr<IResponse> internal_error(std::uint32_t stream_id)
    {
        auto res = std::make_unique<IResponse>(stream_id);
        std::move(*res).with_status(types::Status::INTERNAL_SERVER_ERROR);
        return res;
    }

    /**
     * @brief Sets a header by string name; works for anything.
     * @param name the header name.
     * @param value the header value.
     * @return `*this`, moved, so the chain keeps going.
     */
    IResponse&& with_header(std::string_view name, std::string_view value) && noexcept
    {
        set_header(name, value);
        return std::move(*this);
    }

    /**
     * @brief Sets a header by interned `Token`, skipping the name hash.
     * @param token the header's token.
     * @param value the header value.
     * @return `*this`, moved, so the chain keeps going.
     */
    IResponse&& with_header(types::Token token, std::string_view value) && noexcept
    {
        set_header(token, value);
        return std::move(*this);
    }

    /**
     * @brief Drops a header if set; removing nothing is not an error.
     * @param name the header name to remove.
     * @return `*this`, moved, so the chain keeps going.
     */
    IResponse&& without_header(std::string_view name) && noexcept
    {
        remove_header(name);
        return std::move(*this);
    }

    /**
     * @brief Sets the response status, the W-or-L of the whole thing.
     * @param status the status to set.
     * @return `*this`, moved, so the chain keeps going.
     */
    IResponse&& with_status(types::Status status) && noexcept
    {
        set_status(status);
        return std::move(*this);
    }

    /**
     * @brief Sets the body from any byte range.
     * @tparam R an input range of `std::byte`.
     * @param body_range the byte range to install as the body.
     * @return `*this`, moved, so the chain keeps going.
     */
    template<std::ranges::input_range R>
        requires std::same_as<std::ranges::range_value_t<R>, std::byte>
    IResponse&& with_body(R&& body_range) && noexcept
    {
        set_body(std::forward<R>(body_range));
        return std::move(*this);
    }

    /**
     * @brief Sets the stream id.
     * @param stream_id the stream id to set.
     * @return `*this`, moved, so the chain keeps going.
     */
    IResponse&& with_stream_id(std::uint32_t stream_id) && noexcept
    {
        set_stream_id(stream_id);
        return std::move(*this);
    }

    /**
     * @brief Stashes the method, mirroring the request for context.
     * @note A response has no method of its own; this is borrowed request metadata.
     * @param method the method to set.
     * @return `*this`, moved, so the chain keeps going.
     */
    IResponse&& with_method(types::Method method) && noexcept
    {
        set_header(types::Token::METHOD, types::MethodCodec::to_string(method));
        return std::move(*this);
    }

    /**
     * @brief Sets the Content-Type header.
     * @param content_type the mime type to set.
     * @return `*this`, moved, so the chain keeps going.
     */
    IResponse&& with_content_type(std::string_view content_type) && noexcept
    {
        set_header(types::Token::CONTENT_TYPE, content_type);
        return std::move(*this);
    }

    /**
     * @brief Sets Content-Length from a byte count.
     * @param length the content length to set.
     * @return `*this`, moved, so the chain keeps going.
     */
    IResponse&& with_content_length(std::size_t length) && noexcept
    {
        set_header(types::Token::CONTENT_LENGTH, std::to_string(length));
        return std::move(*this);
    }

    /**
     * @brief Sets Location, the "look over here instead" header.
     * @param location the location to set.
     * @return `*this`, moved, so the chain keeps going.
     */
    IResponse&& with_location(std::string_view location) && noexcept
    {
        set_header(types::Token::LOCATION, location);
        return std::move(*this);
    }

    /**
     * @brief Sets the ETag header.
     * @param etag the etag value to set.
     * @return `*this`, moved, so the chain keeps going.
     */
    IResponse&& with_e_tag(std::string_view etag) && noexcept
    {
        set_header(types::Token::E_TAG, etag);
        return std::move(*this);
    }

    /**
     * @brief Sets the Date header.
     * @param date the date value to set.
     * @return `*this`, moved, so the chain keeps going.
     */
    IResponse&& with_date(std::string_view date) && noexcept
    {
        set_header(types::Token::DATE, date);
        return std::move(*this);
    }

    /**
     * @brief Sets the Server header.
     * @param server the server value to set.
     * @return `*this`, moved, so the chain keeps going.
     */
    IResponse&& with_server(std::string_view server) && noexcept
    {
        set_header(types::Token::SERVER, server);
        return std::move(*this);
    }

    /**
     * @brief Sets the Cache-Control header.
     * @param cache_control the cache-control directives to set.
     * @return `*this`, moved, so the chain keeps going.
     */
    IResponse&& with_cache_control(std::string_view cache_control) && noexcept
    {
        set_header(types::Token::CACHE_CONTROL, cache_control);
        return std::move(*this);
    }

    /**
     * @brief Sets the Last-Modified header.
     * @param last_modified the last-modified value to set.
     * @return `*this`, moved, so the chain keeps going.
     */
    IResponse&& with_last_modified(std::string_view last_modified) && noexcept
    {
        set_header(types::Token::LAST_MODIFIED, last_modified);
        return std::move(*this);
    }

    /**
     * @brief Sets the Set-Cookie header.
     * @param cookie the cookie value to set.
     * @return `*this`, moved, so the chain keeps going.
     */
    IResponse&& with_set_cookie(std::string_view cookie) && noexcept
    {
        set_header(types::Token::SET_COOKIE, cookie);
        return std::move(*this);
    }

    /**
     * @brief Toggles keep-alive for this response's connection.
     * @param keep_alive true to keep it open, false to close after sending.
     * @return `*this`, moved, so the chain keeps going.
     */
    IResponse&& with_keep_alive(bool keep_alive) && noexcept
    {
        set_keep_alive(keep_alive);
        return std::move(*this);
    }

    /**
     * @brief Ends the chain and hands back what was already built.
     * @return `*this`, moved out as the finished response.
     */
    [[nodiscard]] IResponse&& build() && noexcept
    {
        return std::move(*this);
    }

    /**
     * @brief In-place `with_method()`.
     * @param method the method to set.
     */
    void add_method(types::Method method) & noexcept
    {
        set_header(types::Token::METHOD, types::MethodCodec::to_string(method));
    }

    /**
     * @brief In-place `with_content_type()`.
     * @param type the mime type to set.
     */
    void add_content_type(std::string_view type) & noexcept
    {
        set_header(types::Token::CONTENT_TYPE, type);
    }

    /**
     * @brief In-place `with_content_length()`.
     * @param length the content length to set.
     */
    void add_content_length(std::size_t length) & noexcept
    {
        set_header(types::Token::CONTENT_LENGTH, std::to_string(length));
    }

    /**
     * @brief In-place `with_location()`.
     * @param location the location to set.
     */
    void add_location(std::string_view location) & noexcept
    {
        set_header(types::Token::LOCATION, location);
    }

    /**
     * @brief In-place `with_e_tag()`.
     * @param etag the etag value to set.
     */
    void add_e_tag(std::string_view etag) & noexcept
    {
        set_header(types::Token::E_TAG, etag);
    }

    /**
     * @brief In-place `with_date()`.
     * @param date the date value to set.
     */
    void add_date(std::string_view date) & noexcept
    {
        set_header(types::Token::DATE, date);
    }

    /**
     * @brief In-place `with_server()`.
     * @param server the server value to set.
     */
    void add_server(std::string_view server) & noexcept
    {
        set_header(types::Token::SERVER, server);
    }

    /**
     * @brief In-place `with_cache_control()`.
     * @param cache_control the cache-control directives to set.
     */
    void add_cache_control(std::string_view cache_control) & noexcept
    {
        set_header(types::Token::CACHE_CONTROL, cache_control);
    }

    /**
     * @brief In-place `with_last_modified()`.
     * @param last_modified the last-modified value to set.
     */
    void add_last_modified(std::string_view last_modified) & noexcept
    {
        set_header(types::Token::LAST_MODIFIED, last_modified);
    }

    /**
     * @brief In-place `with_set_cookie()`, routed through `add_header()`.
     * @note The only `add_*` that takes the variant dispatch path instead of `set_header()`.
     * @param cookie the cookie value to set.
     */
    void add_set_cookie(std::string_view cookie) & noexcept
    {
        add_header(types::Token::SET_COOKIE, cookie);
    }

    /**
     * @brief In-place `with_status()`.
     * @param status the status to set.
     */
    void add_status(types::Status status) & noexcept
    {
        set_status(status);
    }

    /**
     * @brief In-place `with_keep_alive()`.
     * @param keep_alive true to keep it open, false to close after sending.
     */
    void add_keep_alive(bool keep_alive) & noexcept
    {
        set_keep_alive(keep_alive);
    }

    /**
     * @brief In-place `with_body()`; sets the body from any byte range.
     * @tparam R an input range of `std::byte`.
     * @param body_range the byte range to install as the body.
     */
    template<std::ranges::input_range R>
        requires std::same_as<std::ranges::range_value_t<R>, std::byte>
    void add_body(R&& body_range) & noexcept
    {
        set_body(std::forward<R>(body_range));
    }

    /**
     * @brief In-place `with_stream_id()`.
     * @param stream_id the stream id to set.
     */
    void add_stream_id(std::uint32_t stream_id) & noexcept
    {
        set_stream_id(stream_id);
    }

    /**
     * @brief In-place `with_header()`, taking a name or a `Token`.
     * @param name_or_token the header name, or its interned token.
     * @param value the header value.
     */
    void add_header(
        std::variant<std::string_view, types::Token> name_or_token,
        std::string_view value
    ) & noexcept
    {
        set_header(name_or_token, value);
    }

    /**
     * @brief In-place `without_header()`; drops a header by name or `Token`.
     * @param name the header name or token to remove.
     */
    void pop_header(std::variant<std::string_view, types::Token> name) & noexcept
    {
        remove_header(name);
    }

    /**
     * @brief In-place `replace_header()`; removes then re-sets, by name or `Token`.
     * @param name the header name or token to replace.
     * @param value the new value.
     */
    void replace_header(
        std::variant<std::string_view, types::Token> name,
        std::string_view value
    ) & noexcept
    {
        remove_header(name);
        set_header(name, value);
    }

    /**
     * @brief Stores the stream id directly, no header round-trip.
     * @param stream_id the stream id to store.
     */
    void set_stream_id(std::uint32_t stream_id) & noexcept
    {
        m_stream_id = stream_id;
    }

    /**
     * @brief Returns the stream id this response is tagged with.
     * @return the stream id.
     */
    [[nodiscard]] std::uint32_t get_stream_id() const noexcept
    {
        return m_stream_id;
    }

    /**
     * @brief Sets the response body, taking ownership of `body`.
     * @warning Base impl aborts; every set_body overload funnels into this one.
     * @param body the bytes to install as the response body.
     */
    // FIXME(clang-tidy): performance-unnecessary-value-param — by-value is the genuine
    // sink/move-from signature every real override (e.g. io::http2::Response::set_body() in
    // res.cppm) relies on; changing it here without updating every `override` elsewhere would
    // break virtual dispatch, so it's left as-is.
    virtual void set_body(std::vector<std::byte> body) &
    {
        std::abort();
    } // NOLINT(performance-unnecessary-value-param) — signature must match every override for
      // virtual dispatch

    /**
     * @brief In-place `with_body()`; sets the body from any byte range.
     * @tparam R an input range of `std::byte`.
     * @param body_range the byte range to install as the body.
     */
    template<std::ranges::input_range R>
        requires std::same_as<std::ranges::range_value_t<R>, std::byte> &&
                 (!std::same_as<
                     std::remove_cvref_t<R>,
                     std::vector<std::byte>>) // Prevents ambiguous overload resolution
    void set_body(R&& body_range) &
    {
        set_body(std::ranges::to<std::vector<std::byte>>(std::forward<R>(body_range)));
    }

    /**
     * @brief Sets the response status code.
     * @warning Base impl aborts; every concrete response must override it.
     * @param status the status to set.
     */
    virtual void set_status(types::Status status) &
    {
        std::abort();
    }

    /**
     * @brief Toggles keep-alive for this response's connection.
     * @warning Base impl aborts; must be overridden.
     * @param keep_alive true to keep it open, false to close after sending.
     */
    virtual void set_keep_alive(bool keep_alive) &
    {
        std::abort();
    }

    /**
     * @brief Sets a header by name or `Token`, the funnel every header setter uses.
     * @warning Base impl aborts; must be overridden.
     * @param name_or_token the header name, or its interned token.
     * @param value the header value.
     */
    virtual void
    set_header(std::variant<std::string_view, types::Token> name_or_token, std::string_view value) &
    {
        std::abort();
    }

    /**
     * @brief Removes a header by name or `Token`.
     * @warning Base impl aborts; must be overridden.
     * @param name the header name or token to remove.
     */
    virtual void remove_header(std::variant<std::string_view, types::Token> name) &
    {
        std::abort();
    }

    /**
     * @brief Looks up a header's value by name or `Token`.
     * @warning Base impl aborts; must be overridden.
     * @param name_or_token the header name, or its interned token.
     * @return the header's value.
     */
    [[nodiscard]] virtual std::string_view
    find_header(std::variant<std::string_view, types::Token> name_or_token) const noexcept
    {
        std::abort();
    }

    /**
     * @brief Returns the response status.
     * @warning Base impl aborts; must be overridden.
     * @return the status code set on this response.
     */
    [[nodiscard]] virtual types::Status get_status() const noexcept
    {
        std::abort();
    }

    /**
     * @brief Returns a mutable view over the response body.
     * @warning Base impl aborts; must be overridden.
     * @return a mutable `BufferView` over the body bytes.
     */
    [[nodiscard]] virtual ::io::buffering::BufferView& get_body() noexcept
    {
        std::abort();
    }

    /**
     * @brief Returns a read-only view over the response body.
     * @warning Base impl aborts; must be overridden.
     * @return a const `BufferView` over the body bytes.
     */
    [[nodiscard]] virtual const ::io::buffering::BufferView& get_body() const noexcept
    {
        std::abort();
    }

    /**
     * @brief Returns every header currently set on this response.
     * @warning Base impl aborts; must be overridden.
     * @return the headers as `HeaderEntry` values.
     */
    [[nodiscard]] virtual std::vector<HeaderEntry> get_headers() const noexcept
    {
        std::abort();
    }

    /**
     * @brief Returns just the Set-Cookie headers.
     * @warning Base impl aborts; must be overridden.
     * @return the Set-Cookie entries.
     */
    [[nodiscard]] virtual std::vector<HeaderEntry> get_set_cookies() const noexcept
    {
        std::abort();
    }

    /**
     * @brief Returns the human-readable status text, e.g. "OK".
     * @warning Base impl aborts; must be overridden.
     * @return the status text.
     */
    [[nodiscard]] virtual std::string_view get_status_text() const noexcept
    {
        std::abort();
    }

    /**
     * @brief Returns the content-type header.
     * @warning Base impl aborts; must be overridden.
     * @return the content-type string.
     */
    [[nodiscard]] virtual std::string_view get_content_type() const noexcept
    {
        std::abort();
    }

    /**
     * @brief Returns Content-Length already parsed to a number.
     * @warning Base impl aborts; must be overridden.
     * @return the content length.
     */
    [[nodiscard]] virtual std::size_t get_content_length() const noexcept
    {
        std::abort();
    }

    /**
     * @brief Returns the location header.
     * @warning Base impl aborts; must be overridden.
     * @return the location string.
     */
    [[nodiscard]] virtual std::string_view get_location() const noexcept
    {
        std::abort();
    }

    /**
     * @brief Returns the etag header.
     * @warning Base impl aborts; must be overridden.
     * @return the etag string.
     */
    [[nodiscard]] virtual std::string_view get_etag() const noexcept
    {
        std::abort();
    }

    /**
     * @brief Returns the date header.
     * @warning Base impl aborts; must be overridden.
     * @return the date string.
     */
    [[nodiscard]] virtual std::string_view get_date() const noexcept
    {
        std::abort();
    }

    /**
     * @brief Returns the server header.
     * @warning Base impl aborts; must be overridden.
     * @return the server string.
     */
    [[nodiscard]] virtual std::string_view get_server() const noexcept
    {
        std::abort();
    }

    /**
     * @brief Returns the cache-control header.
     * @warning Base impl aborts; must be overridden.
     * @return the cache-control string.
     */
    [[nodiscard]] virtual std::string_view get_cache_control() const noexcept
    {
        std::abort();
    }

    /**
     * @brief Returns the last-modified header.
     * @warning Base impl aborts; must be overridden.
     * @return the last-modified string.
     */
    [[nodiscard]] virtual std::string_view get_last_modified() const noexcept
    {
        std::abort();
    }

    /**
     * @brief Whether the connection stays open after this response is sent.
     * @warning Base impl aborts; must be overridden.
     * @return true if keep-alive is on.
     */
    [[nodiscard]] virtual bool is_keep_alive() const noexcept
    {
        std::abort();
    }

    /**
     * @brief Whether the status is in the 1xx informational range.
     * @warning Base impl aborts; must be overridden.
     * @return true for 1xx statuses.
     */
    [[nodiscard]] virtual bool is_informational() const noexcept
    {
        std::abort();
    }

    /**
     * @brief Whether the status is in the 2xx success range.
     * @warning Base impl aborts; must be overridden.
     * @return true for 2xx statuses.
     */
    [[nodiscard]] virtual bool is_success() const noexcept
    {
        std::abort();
    }

    /**
     * @brief Whether the status is in the 3xx redirection range.
     * @warning Base impl aborts; must be overridden.
     * @return true for 3xx statuses.
     */
    [[nodiscard]] virtual bool is_redirection() const noexcept
    {
        std::abort();
    }

    /**
     * @brief Whether the status is in the 4xx range, i.e. the caller's fault.
     * @warning Base impl aborts; must be overridden.
     * @return true for 4xx statuses.
     */
    [[nodiscard]] virtual bool is_client_error() const noexcept
    {
        std::abort();
    }

    /**
     * @brief Whether the status is in the 5xx range, i.e. the server's fault.
     * @warning Base impl aborts; must be overridden.
     * @return true for 5xx statuses.
     */
    [[nodiscard]] virtual bool is_server_error() const noexcept
    {
        std::abort();
    }

private:
    std::uint32_t m_stream_id;
};

} // namespace interfaces::io

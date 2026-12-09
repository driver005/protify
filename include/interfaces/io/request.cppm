export module interfaces:io_request;

import std;
import io_buffering;
import utils_encode;
import :io_types;
import :io_header;

export namespace interfaces::io {

// CRTP base for protocol-agnostic requests (HTTP/1–3, gRPC, WebSocket, …).
// Protocols without header/body support inherit no-op defaults.
// All mutators return Derived& for builder chaining.
class IRequest
{
public:
    /**
     * @brief Builds a request on `stream_id`, with the timeout still at zero.
     * @param stream_id the stream this request rides on.
     */
    IRequest(std::uint32_t stream_id) :
        m_stream_id{stream_id},
        m_timeout{std::chrono::milliseconds::zero()}
    {
    }

    /**
     * @brief Default ctor: stream id 0, timeout zero.
     */
    IRequest() :
        IRequest{0} {};

    /**
     * @brief Defaulted copy; few members, nothing to hand-manage.
     */
    IRequest(const IRequest&) = default;
    /**
     * @brief Defaulted copy assignment, same story.
     */
    IRequest& operator=(const IRequest&) = default;
    /**
     * @brief Defaulted move, no resources to shuffle.
     */
    IRequest(IRequest&&) = default;
    /**
     * @brief Defaulted move assignment, rounding out the set.
     */
    IRequest& operator=(IRequest&&) = default;

    /**
     * @brief Defaulted virtual dtor, so derived requests clean up through the base pointer.
     */
    virtual ~IRequest() = default;

    /**
     * @brief Builds a GET request tagged with `stream_id` and aimed at `path`.
     * @param stream_id the stream id to tag the new request with.
     * @param path the request path or target.
     * @return a heap-allocated request with GET and `path` already set.
     */
    [[nodiscard]] static std::unique_ptr<IRequest>
    get(std::uint32_t stream_id, std::string_view path)
    {
        auto req = std::make_unique<IRequest>(stream_id);
        std::move(*req).with_method(types::Method::GET).with_path(path);
        return req;
    }

    /**
     * @brief Builds a HEAD request tagged with `stream_id` and aimed at `path`.
     * @param stream_id the stream id to tag the new request with.
     * @param path the request path or target.
     * @return a heap-allocated request with HEAD and `path` already set.
     */
    [[nodiscard]] static std::unique_ptr<IRequest>
    head(std::uint32_t stream_id, std::string_view path)
    {
        auto req = std::make_unique<IRequest>(stream_id);
        std::move(*req).with_method(types::Method::HEAD).with_path(path);
        return req;
    }

    /**
     * @brief Builds a POST request tagged with `stream_id` and aimed at `path`.
     * @param stream_id the stream id to tag the new request with.
     * @param path the request path or target.
     * @return a heap-allocated request with POST and `path` already set.
     */
    [[nodiscard]] static std::unique_ptr<IRequest>
    post(std::uint32_t stream_id, std::string_view path)
    {
        auto req = std::make_unique<IRequest>(stream_id);
        std::move(*req).with_method(types::Method::POST).with_path(path);
        return req;
    }

    /**
     * @brief Builds a PUT request tagged with `stream_id` and aimed at `path`.
     * @param stream_id the stream id to tag the new request with.
     * @param path the request path or target.
     * @return a heap-allocated request with PUT and `path` already set.
     */
    [[nodiscard]] static std::unique_ptr<IRequest>
    put(std::uint32_t stream_id, std::string_view path)
    {
        auto req = std::make_unique<IRequest>(stream_id);
        std::move(*req).with_method(types::Method::PUT).with_path(path);
        return req;
    }

    /**
     * @brief Builds a DELETE request tagged with `stream_id` and aimed at `path`.
     * @param stream_id the stream id to tag the new request with.
     * @param path the request path or target.
     * @return a heap-allocated request with DELETE and `path` already set.
     */
    [[nodiscard]] static std::unique_ptr<IRequest>
    del(std::uint32_t stream_id, std::string_view path)
    {
        auto req = std::make_unique<IRequest>(stream_id);
        std::move(*req).with_method(types::Method::DELETE).with_path(path);
        return req;
    }

    /**
     * @brief Builds a PATCH request tagged with `stream_id` and aimed at `path`.
     * @param stream_id the stream id to tag the new request with.
     * @param path the request path or target.
     * @return a heap-allocated request with PATCH and `path` already set.
     */
    [[nodiscard]] static std::unique_ptr<IRequest>
    patch(std::uint32_t stream_id, std::string_view path)
    {
        auto req = std::make_unique<IRequest>(stream_id);
        std::move(*req).with_method(types::Method::PATCH).with_path(path);
        return req;
    }

    /**
     * @brief Builds an OPTIONS request tagged with `stream_id` and aimed at `path`.
     * @param stream_id the stream id to tag the new request with.
     * @param path the request path or target.
     * @return a heap-allocated request with OPTIONS and `path` already set.
     */
    [[nodiscard]] static std::unique_ptr<IRequest>
    options(std::uint32_t stream_id, std::string_view path)
    {
        auto req = std::make_unique<IRequest>(stream_id);
        std::move(*req).with_method(types::Method::OPTIONS).with_path(path);
        return req;
    }

    /**
     * @brief Sets the method from the `Method` enum; prefer this over the string overload.
     * @param method the HTTP method to set.
     * @return `*this`, moved, so the chain keeps going.
     */
    IRequest&& with_method(types::Method method) &&
    {
        set_header(types::Token::METHOD, types::MethodCodec::to_string(method));
        return std::move(*this);
    }

    /**
     * @brief Sets the method from a raw string, for verbs the enum does not cover.
     * @param method the method string to set.
     * @return `*this`, moved, so the chain keeps going.
     */
    IRequest&& with_method(std::string_view method) &&
    {
        set_header(types::Token::METHOD, method);
        return std::move(*this);
    }

    /**
     * @brief Sets the request path.
     * @param path the path to set.
     * @return `*this`, moved, so the chain keeps going.
     */
    IRequest&& with_path(std::string_view path) &&
    {
        set_header(types::Token::PATH, path);
        return std::move(*this);
    }

    /**
     * @brief Sets the URI scheme, e.g. http or https.
     * @param schema the scheme to set.
     * @return `*this`, moved, so the chain keeps going.
     */
    IRequest&& with_scheme(std::string_view schema) &&
    {
        set_header(types::Token::SCHEME, schema);
        return std::move(*this);
    }

    /**
     * @brief Sets the authority, host with an optional port.
     * @param authority the authority to set.
     * @return `*this`, moved, so the chain keeps going.
     */
    IRequest&& with_authority(std::string_view authority) &&
    {
        set_header(types::Token::AUTHORITY, authority);
        return std::move(*this);
    }

    /**
     * @brief Sets a header by string name; the general-purpose one.
     * @param name the header name.
     * @param value the header value.
     * @return `*this`, moved, so the chain keeps going.
     */
    IRequest&& with_header(std::string_view name, std::string_view value) &&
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
    IRequest&& with_header(types::Token token, std::string_view value) &&
    {
        set_header(token, value);
        return std::move(*this);
    }

    /**
     * @brief Drops a header if set; removing nothing is not an error.
     * @param name the header name to remove.
     * @return `*this`, moved, so the chain keeps going.
     */
    IRequest&& without_header(std::string_view name) && noexcept
    {
        remove_header(name);
        return std::move(*this);
    }

    /**
     * @brief Removes then re-sets a header by name, replacing rather than duplicating it.
     * @param name the header name to replace.
     * @param value the new value.
     * @return `*this`, moved, so the chain keeps going.
     */
    IRequest&& replace_header(std::string_view name, std::string_view value) && noexcept
    {
        remove_header(name);
        set_header(name, value);
        return std::move(*this);
    }

    /**
     * @brief Removes then re-sets a header by `Token`, same as the name overload.
     * @param token the header's token to replace.
     * @param value the new value.
     * @return `*this`, moved, so the chain keeps going.
     */
    IRequest&& replace_header(types::Token token, std::string_view value) && noexcept
    {
        remove_header(token);
        set_header(token, value);
        return std::move(*this);
    }

    /**
     * @brief Wipes every header off this request.
     * @note The call inside resolves to the separate `&`-qualified virtual, not to itself.
     * @return `*this`, moved, so the chain keeps going.
     */
    IRequest&& clear_headers() && noexcept
    {
        clear_headers();
        return std::move(*this);
    }

    /**
     * @brief Url-encodes and appends a `key=value` query parameter.
     * @param key the query key, url-encoded.
     * @param value the query value, url-encoded.
     * @return `*this`, moved, so the chain keeps going.
     */
    IRequest&& with_query(std::string_view key, std::string_view value) &&
    {
        add_query(key, value);
        return std::move(*this);
    }

    /**
     * @brief Sets `Authorization: Bearer <token>`.
     * @param token the bearer token.
     * @return `*this`, moved, so the chain keeps going.
     */
    IRequest&& with_bearer_auth(std::string_view token) &&
    {
        set_header(types::Token::AUTHORIZATION, "Bearer " + std::string(token));
        return std::move(*this);
    }

    /**
     * @brief Sets `Authorization: Basic <base64(user:password)>`.
     * @param user the username.
     * @param password the password.
     * @return `*this`, moved, so the chain keeps going.
     */
    IRequest&& with_basic_auth(std::string_view user, std::string_view password) &&
    {
        set_header(
            types::Token::AUTHORIZATION,
            "Basic " + utils::encode::base64_encode(std::string(user) + ":" + std::string(password))
        );
        return std::move(*this);
    }

    /**
     * @brief Sets the Content-Type header.
     * @param mime the mime type to set.
     * @return `*this`, moved, so the chain keeps going.
     */
    IRequest&& with_content_type(std::string_view mime) &&
    {
        set_header(types::Token::CONTENT_TYPE, mime);
        return std::move(*this);
    }

    /**
     * @brief Sets the Accept header.
     * @param mime the mime type to accept.
     * @return `*this`, moved, so the chain keeps going.
     */
    IRequest&& with_accept(std::string_view mime) &&
    {
        set_header(types::Token::ACCEPT, mime);
        return std::move(*this);
    }

    /**
     * @brief Sets the User-Agent header.
     * @param user the user-agent string.
     * @return `*this`, moved, so the chain keeps going.
     */
    IRequest&& with_user_agent(std::string_view user) &&
    {
        set_header(types::Token::USER_AGENT, user);
        return std::move(*this);
    }

    /**
     * @brief Sets the request timeout, so a dead peer cannot stall it forever.
     * @param timeout how long before this request counts as timed out.
     * @return `*this`, moved, so the chain keeps going.
     */
    IRequest&& with_timeout(std::chrono::milliseconds timeout) && noexcept
    {
        set_timeout(timeout);
        return std::move(*this);
    }

    /**
     * @brief Toggles skipping response decompression.
     * @param disable true to disable decompression (default), false to keep it.
     * @return `*this`, moved, so the chain keeps going.
     */
    IRequest&& with_no_decompress(bool disable = true) && noexcept
    {
        set_no_decompress(disable);
        return std::move(*this);
    }

    /**
     * @brief Sets the target address for this request.
     * @param addr the address to set.
     * @return `*this`, moved, so the chain keeps going.
     */
    IRequest&& with_addr(std::string_view addr) && noexcept
    {
        set_addr(addr);
        return std::move(*this);
    }

    /**
     * @brief Sets the stream id.
     * @param stream_id the stream id to set.
     * @return `*this`, moved, so the chain keeps going.
     */
    IRequest&& with_stream_id(std::uint32_t stream_id) && noexcept
    {
        set_stream_id(stream_id);
        return std::move(*this);
    }

    /**
     * @brief Ends the chain and hands back what was already built.
     * @return `*this`, moved out as the finished request.
     */
    [[nodiscard]] IRequest&& build() &&
    {
        return std::move(*this);
    }

    /**
     * @brief In-place `with_method(Method)`; mutates `*this` instead of chaining.
     * @param method the HTTP method to set.
     */
    void add_method(types::Method method) & noexcept
    {
        set_header(types::Token::METHOD, types::MethodCodec::to_string(method));
    }

    /**
     * @brief In-place `with_method(string_view)`.
     * @param method the method string to set.
     */
    void add_method(std::string_view method) & noexcept
    {
        set_header(types::Token::METHOD, method);
    }

    /**
     * @brief In-place `with_path()`.
     * @param path the path to set.
     */
    void add_path(std::string_view path) & noexcept
    {
        set_header(types::Token::PATH, path);
    }

    /**
     * @brief In-place `with_scheme()`.
     * @param schema the scheme to set.
     */
    void add_scheme(std::string_view schema) & noexcept
    {
        set_header(types::Token::SCHEME, schema);
    }

    /**
     * @brief In-place `with_authority()`.
     * @param authority the authority to set.
     */
    void add_authority(std::string_view authority) & noexcept
    {
        set_header(types::Token::AUTHORITY, authority);
    }

    /**
     * @brief Appends a url-encoded `key=value` pair onto the existing path.
     * @note Picks `?` or `&` itself, and starts from `/` when the path is empty.
     * @param key the query key, url-encoded.
     * @param value the query value, url-encoded.
     */
    void add_query(std::string_view key, std::string_view value) & noexcept
    {
        auto path_field = get_path();
        std::string new_path;

        // No path set yet — start from root so there's always something to append the query
        // onto.
        if (path_field.empty()) {
            new_path = "/";
        } else {
            new_path = std::string(path_field);
        }

        // Bet — a query string already going means the next param needs `&`, otherwise this is
        // the first one so `?` kicks it off.
        new_path += new_path.contains('?') ? '&' : '?';
        new_path += utils::encode::url_encode(key);
        new_path += '=';
        new_path += utils::encode::url_encode(value);

        // Push the rebuilt path (query and all) back as the header — there's no separate
        // query-string field, it all lives folded into :path.
        set_header(types::Token::PATH, new_path);
    }

    /**
     * @brief In-place `with_bearer_auth()`.
     * @param token the bearer token.
     */
    void add_bearer_auth(std::string_view token) & noexcept
    {
        set_header(types::Token::AUTHORIZATION, "Bearer " + std::string(token));
    }

    /**
     * @brief In-place `with_basic_auth()`.
     * @param user the username.
     * @param password the password.
     */
    void add_basic_auth(std::string_view user, std::string_view password) & noexcept
    {
        set_header(
            types::Token::AUTHORIZATION,
            "Basic " + utils::encode::base64_encode(std::string(user) + ":" + std::string(password))
        );
    }

    /**
     * @brief In-place `with_content_type()`.
     * @param mime the mime type to set.
     */
    void add_content_type(std::string_view mime) & noexcept
    {
        set_header(types::Token::CONTENT_TYPE, mime);
    }

    /**
     * @brief In-place `with_accept()`.
     * @param mime the mime type to accept.
     */
    void add_accept(std::string_view mime) & noexcept
    {
        set_header(types::Token::ACCEPT, mime);
    }

    /**
     * @brief In-place `with_user_agent()`.
     * @param user the user-agent string.
     */
    void add_user_agent(std::string_view user) & noexcept
    {
        set_header(types::Token::USER_AGENT, user);
    }

    /**
     * @brief In-place `with_timeout()`.
     * @param timeout the timeout to set.
     */
    void add_timeout(std::chrono::milliseconds timeout) & noexcept
    {
        set_timeout(timeout);
    }

    /**
     * @brief In-place `with_no_decompress()`.
     * @param disable true to disable decompression (default), false to keep it.
     */
    void add_no_decompress(bool disable = true) & noexcept
    {
        set_no_decompress(disable);
    }

    /**
     * @brief Supposed to set the target address, but it currently stomps `Authorization`.
     * @warning Real bug: this calls `set_header(AUTHORIZATION, addr)`, not `set_addr()`.
     * @param addr written into the Authorization header, per the bug above.
     */
    void add_addr(std::string_view addr) & noexcept
    {
        set_header(types::Token::AUTHORIZATION, addr);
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
     * @brief Stores the timeout directly.
     * @param timeout the timeout to store.
     */
    void set_timeout(std::chrono::milliseconds timeout) & noexcept
    {
        m_timeout = timeout;
    }

    /**
     * @brief Returns the stream id this request is tagged with.
     * @return the stream id.
     */
    [[nodiscard]] std::uint32_t get_stream_id() const noexcept
    {
        return m_stream_id;
    }

    /**
     * @brief Returns the configured timeout.
     * @return the timeout for this request.
     */
    [[nodiscard]] const std::chrono::milliseconds& get_timeout() const noexcept
    {
        return m_timeout;
    }

    // --- Virtual Interface ---

    /**
     * @brief Sets a header by name or `Token`, the funnel every header setter uses.
     * @warning Base impl calls `std::abort()`; each concrete request must override it.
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
     * @brief Wipes every header off this request.
     * @warning Base impl aborts; must be overridden.
     * @note The rvalue `clear_headers() &&` wrapper routes into this one.
     */
    virtual void clear_headers() & noexcept
    {
        std::abort();
    }

    /**
     * @brief Toggles skipping response decompression for this request.
     * @warning Base impl aborts; must be overridden.
     * @param disable true to disable decompression, false to keep it.
     */
    virtual void set_no_decompress(bool disable) & noexcept
    {
        std::abort();
    }

    /**
     * @brief Sets the target address for this request.
     * @warning Base impl aborts; must be overridden.
     * @param addr the address to set.
     */
    virtual void set_addr(std::string_view addr) & noexcept
    {
        std::abort();
    }

    /**
     * @brief Sets the request body, taking ownership of `body`.
     * @warning Base impl aborts; every set_body overload funnels into this one.
     * @param body the bytes to install as the request body.
     */
    // FIXME(clang-tidy): cppcoreguidelines-rvalue-reference-param-not-moved — base impl aborts
    // and never touches `body`; every override's signature must match this one exactly for
    // dispatch, so the param can't be dropped or changed.
    virtual void set_body(std::vector<std::byte>&& body) &
    {
        std::abort();
    } // NOLINT(cppcoreguidelines-rvalue-reference-param-not-moved) — signature must match every
      // override for virtual dispatch

    /**
     * @brief Sets the body from any byte range, forwarding to the virtual overload.
     * @tparam R an input range of `std::byte`, not a `std::vector<std::byte>`.
     * @param body_range the byte range to copy into the body.
     */
    template<std::ranges::input_range R>
        requires std::same_as<std::ranges::range_value_t<R>, std::byte> &&
                 (!std::same_as<std::remove_cvref_t<R>, std::vector<std::byte>>)
    void set_body(R&& body_range) &
    {
        set_body(std::ranges::to<std::vector<std::byte>>(std::forward<R>(body_range)));
    }

    /**
     * @brief Returns the method header, GET, POST, whatever was set.
     * @warning Base impl aborts; must be overridden.
     * @return the method string.
     */
    [[nodiscard]] virtual std::string_view get_method() const noexcept
    {
        std::abort();
    }

    /**
     * @brief Returns the path header.
     * @warning Base impl aborts; must be overridden.
     * @return the path string.
     */
    [[nodiscard]] virtual std::string_view get_path() const noexcept
    {
        std::abort();
    }

    /**
     * @brief Returns the host.
     * @warning Base impl aborts; must be overridden.
     * @return the host string.
     */
    [[nodiscard]] virtual std::string_view get_host() const noexcept
    {
        std::abort();
    }

    /**
     * @brief Returns the scheme header.
     * @warning Base impl aborts; must be overridden.
     * @return the scheme string.
     */
    [[nodiscard]] virtual std::string_view get_scheme() const noexcept
    {
        std::abort();
    }

    /**
     * @brief Returns the authority header.
     * @warning Base impl aborts; must be overridden.
     * @return the authority string.
     */
    [[nodiscard]] virtual std::string_view get_authority() const noexcept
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
     * @brief Returns the accept header.
     * @warning Base impl aborts; must be overridden.
     * @return the accept string.
     */
    [[nodiscard]] virtual std::string_view get_accept() const noexcept
    {
        std::abort();
    }

    /**
     * @brief Returns the user-agent header.
     * @warning Base impl aborts; must be overridden.
     * @return the user-agent string.
     */
    [[nodiscard]] virtual std::string_view get_user_agent() const noexcept
    {
        std::abort();
    }

    /**
     * @brief Returns the authorization header, which is sensitive material.
     * @warning Base impl aborts; must be overridden.
     * @return the authorization string.
     */
    [[nodiscard]] virtual std::string_view get_authorization() const noexcept
    {
        std::abort();
    }

    /**
     * @brief Returns a mutable view over the request body.
     * @warning Base impl aborts; must be overridden.
     * @return a mutable `BufferView` over the body bytes.
     */
    [[nodiscard]] virtual ::io::buffering::BufferView& get_body() noexcept
    {
        std::abort();
    }

    /**
     * @brief Returns a read-only view over the request body.
     * @warning Base impl aborts; must be overridden.
     * @return a const `BufferView` over the body bytes.
     */
    [[nodiscard]] virtual const ::io::buffering::BufferView& get_body() const noexcept
    {
        std::abort();
    }

    /**
     * @brief Copies the body bytes into a string.
     * @note `BufferView` may span several nodes, so no contiguous `string_view` exists.
     * @return the body as text.
     */
    [[nodiscard]] std::string body_as_string() const
    {
        std::string out;
        for (const std::byte byte: get_body()) {
            out += static_cast<char>(byte);
        }
        return out;
    }

    /**
     * @brief Returns every header currently set on this request.
     * @warning Base impl aborts; must be overridden.
     * @return the headers as `HeaderEntry` values.
     */
    [[nodiscard]] virtual std::vector<HeaderEntry> get_headers() const noexcept
    {
        std::abort();
    }

private:
    std::uint32_t m_stream_id;
    std::chrono::milliseconds m_timeout;
}; // namespace interfaces::io

} // namespace interfaces::io

export module protify:route_builder;

import std;
import interfaces;
import router;
import :types;
import :request;
import :response;

export namespace protify {

/**
 * @brief Simple route registration surface for the SDK.
 *
 * Extracted from the core router: this class owns a `RouterContext`, registers leaf routes
 * through the core `Router`/`Route` primitives, and compiles the whole thing into a
 * `RouteHandler` on `build()`. Global middleware registered with `use()` runs on every request
 * before the route trie is walked.
 */
class RouteBuilder
{
public:
    /// @brief A route handler: receives the request view and the response writer.
    using Handler = std::function<void(Request&, Response&)>;

    RouteBuilder() = default;

    RouteBuilder(const RouteBuilder&) = delete;
    RouteBuilder& operator=(const RouteBuilder&) = delete;
    RouteBuilder(RouteBuilder&&) = delete;
    RouteBuilder& operator=(RouteBuilder&&) = delete;

    /**
     * @brief Appends a global middleware, run on every request in registration order.
     * @param middleware the middleware to append.
     * @return `*this`, for chaining.
     */
    RouteBuilder& use(interfaces::MiddlewareFn middleware)
    {
        ensure_mutable();
        m_global_middleware.push_back(middleware);
        return *this;
    }

    /**
     * @brief Registers a handler for `method` at `path`.
     *
     * Paths may span several segments (`"users/:id/posts"`), use `:name` for a parameter and
     * `*` for a wildcard. Duplicate scopes merge at build time.
     * @param method the HTTP method to bind.
     * @param path the route path.
     * @param handler the handler to run.
     * @return `*this`, for chaining.
     */
    RouteBuilder& route(Method method, std::string_view path, Handler handler)
    {
        ensure_mutable();
        router::Router<> router{m_context, path};
        m_context[router.get_router_index()].add_handler_in_place(
            method,
            adapt(std::move(handler))
        );
        return *this;
    }

    RouteBuilder& get(std::string_view path, Handler handler)
    {
        return route(Method::GET, path, std::move(handler));
    }

    RouteBuilder& post(std::string_view path, Handler handler)
    {
        return route(Method::POST, path, std::move(handler));
    }

    RouteBuilder& put(std::string_view path, Handler handler)
    {
        return route(Method::PUT, path, std::move(handler));
    }

    RouteBuilder& patch(std::string_view path, Handler handler)
    {
        return route(Method::PATCH, path, std::move(handler));
    }

    RouteBuilder& del(std::string_view path, Handler handler)
    {
        return route(Method::DELETE, path, std::move(handler));
    }

    RouteBuilder& head(std::string_view path, Handler handler)
    {
        return route(Method::HEAD, path, std::move(handler));
    }

    RouteBuilder& options(std::string_view path, Handler handler)
    {
        return route(Method::OPTIONS, path, std::move(handler));
    }

    /**
     * @brief Compiles every registered route into a dispatchable handler.
     *
     * One-shot: the backing router context is consumed. Calling this twice throws.
     * @return the compiled route handler.
     */
    [[nodiscard]] router::RouteHandler<> build()
    {
        ensure_mutable();
        m_built = true;
        auto handler = router::RouterCompiler::build(std::move(m_context));
        for (const auto middleware: m_global_middleware) {
            handler.add_global_middleware(middleware);
        }
        return handler;
    }

    /**
     * @brief Escape hatch: the backing router context, before `build()` consumes it.
     * @return the router context.
     */
    [[nodiscard]] router::RouterContext<>& context() noexcept
    {
        return m_context;
    }

private:
    static interfaces::HandlerFn adapt(Handler handler)
    {
        return [handler = std::move(handler)](
                   interfaces::io::IRequest& request,
                   interfaces::io::IResponse& response,
                   std::function<void()> send
               )
        {
            Request request_view{request};
            Response response_writer{response, std::move(send)};
            handler(request_view, response_writer);
            if (!response_writer.sent()) {
                response_writer.send();
            }
        };
    }

    void ensure_mutable() const
    {
        if (m_built) {
            throw std::runtime_error("RouteBuilder already built");
        }
    }

    router::RouterContext<> m_context{};
    std::vector<interfaces::MiddlewareFn> m_global_middleware{};
    bool m_built{false};
};

} // namespace protify

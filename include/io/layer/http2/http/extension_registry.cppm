export module io_layer_http2:http_extension_registry;

import std;
import interfaces;
import :settings;


export import :http_extension;
export namespace io::layer::http2 {

class HttpExtensionRegistry
{
public:
    /**
     * @brief Registers an extension so it starts receiving hook calls.
     * @note No-op if `extension` is null. There is no unregister.
     * @param extension the extension instance to add.
     */
    void add_extension(std::shared_ptr<IHttpExtension> extension)
    {
        if (extension) {
            m_extensions.push_back(std::move(extension));
        }
    }

    /**
     * @brief Whether any extension is registered.
     * @return true if at least one extension is registered.
     */
    [[nodiscard]] bool has_extensions() const noexcept
    {
        return !m_extensions.empty();
    }

    /**
     * @brief Every registered extension, in registration order.
     * @return the registered extensions.
     */
    [[nodiscard]] const std::vector<std::shared_ptr<IHttpExtension>>&
    get_extensions() const noexcept
    {
        return m_extensions;
    }

    /**
     * @brief Runs `fn` on every extension, in registration order; zero iterations if none.
     * @tparam Fn a callable taking the registered `std::shared_ptr<IHttpExtension>` (by ref).
     * @param fn the functor to run against each extension.
     */
    template<typename Fn>
    void for_each(Fn&& fn) const
    {
        for (const auto& extension: m_extensions) {
            fn(extension);
        }
    }

private:
    std::vector<std::shared_ptr<IHttpExtension>> m_extensions;
};

} // namespace io::layer::http2

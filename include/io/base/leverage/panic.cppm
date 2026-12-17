module;

#ifdef _WIN32
    #include <winsock2.h>
#endif

#include <cerrno>
#include <format>
#include <print>
#include <source_location>
#include <stdexcept>
#include <string_view>
#include <system_error>

export module io_base_leverage:panic;

import std;

export namespace io::base::leverage {

/** @brief Stateless error path helper; throws std::system_error with source location. */
class Panic
{
public:
    [[noreturn]] void operator()(
        std::string_view msg,
        int err,
        std::source_location loc = std::source_location::current()
    ) const
    {
        throw std::system_error(
            err,
            std::system_category(),
            std::format("{} at {}:{}", msg, loc.file_name(), loc.line())
        );
    }

    void on_err(std::string_view msg, int ret, bool ignore_eagain = false) const
    {
        if (ret < 0 && (!ignore_eagain ||
#ifdef _WIN32
                        ret != -WSAEWOULDBLOCK
#else
                        ret != -EAGAIN
#endif
                        )) {
            (*this)(msg, -ret);
        }
    }
};

/** @brief Stateless debug printer; compiled away when verbose tracing is disabled. */
class VerbosePrinter
{
public:
    [[nodiscard]] static consteval bool enabled()
    {
        return false;
    }

    template<typename... Args>
    constexpr void print(std::string_view fmt, Args&&... args) const
    {
        if constexpr (enabled()) {
            std::println(fmt, std::forward<Args>(args)...);
        }
    }
};

} // namespace io::base::leverage

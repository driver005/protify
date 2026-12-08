#include <cstdio>

import std;
import protify;

int main(int argc, char** argv)
{
    protify::ClientOptions options;
    if (argc > 1) {
        options.address = argv[1];
    }
    if (argc > 2) {
        options.port = static_cast<std::uint16_t>(std::stoi(argv[2]));
    }
    if (argc > 3) {
        options.verify_peer = std::string_view{argv[3]} == "verify";
    }

    std::mutex mutex;
    std::condition_variable done_cv;
    bool done = false;
    int exit_code = 1;

    protify::Client client{std::move(options)};
    auto sent = client.get(
        "/health",
        [&](std::expected<protify::ResponseData, std::string> result)
        {
            std::lock_guard lock{mutex};
            if (result) {
                std::println("{} {}", protify::StatusInfo::code(result->status), result->body);
                exit_code = 0;
            } else {
                std::println(stderr, "request failed: {}", result.error());
            }
            done = true;
            done_cv.notify_all();
        }
    );
    if (!sent) {
        std::println(stderr, "send failed: {}", sent.error());
        return 1;
    }

    std::unique_lock lock{mutex};
    done_cv.wait(
        lock,
        [&]
        {
            return done;
        }
    );
    return exit_code;
}

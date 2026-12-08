import std;
import protify;

int main(int argc, char** argv)
{
    protify::ServerOptions options;
    if (argc > 1) {
        options.address = argv[1];
    }
    if (argc > 2) {
        options.port = static_cast<std::uint16_t>(std::stoi(argv[2]));
    }
    if (argc > 3) {
        options.cert = argv[3];
    }
    if (argc > 4) {
        options.key = argv[4];
    }

    protify::Server server{std::move(options)};
    server.get(
        "/",
        [](protify::Request&, protify::Response& response)
        {
            response.text("hello from protify");
        }
    );
    server.get(
        "/health",
        [](protify::Request&, protify::Response& response)
        {
            response.json(R"({"status":"ok"})");
        }
    );
    return server.listen();
}

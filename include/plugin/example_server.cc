import std;
import plugin_server_runtime;

int main(int argc, char** argv)
{

    plugin::ServerRuntimeOptions options;
    if (argc > 1) {
        options.plugin_directory = argv[1];
    }
    if (argc > 2) {
        options.config_path = argv[2];
    }

    plugin::ServerRuntime runtime{std::move(options)};
    return runtime.run();
}

#include <gtest/gtest.h>

import std;
import io_layer_http2;
import io_types;
import io_buffering;
import shared;
import error;
import interfaces;
import io_base_compressions;

namespace io::layer::http2::tests {


// Minimal concrete extension used purely to exercise HttpExtensionRegistry's fan-out —
// records how many times each hook of interest fired and its own name.
class RecordingExtension final : public IHttpExtension
{
public:
    explicit RecordingExtension(std::string name) :
        m_name{std::move(name)}
    {
    }

    [[nodiscard]] std::string_view name() const noexcept override
    {
        return m_name;
    }

    void on_connection_open() override
    {
        ++m_connection_open_count;
    }

    void on_stream_open(std::uint32_t stream_id) override
    {
        m_last_stream_opened = stream_id;
    }

    [[nodiscard]] int get_connection_open_count() const noexcept
    {
        return m_connection_open_count;
    }

    [[nodiscard]] std::uint32_t get_last_stream_opened() const noexcept
    {
        return m_last_stream_opened;
    }

private:
    std::string m_name;
    int m_connection_open_count{0};
    std::uint32_t m_last_stream_opened{0};
};

TEST(HttpExtensionRegistry, starts_with_no_extensions_registered)
{
        HttpExtensionRegistry registry;

        EXPECT_TRUE((not registry.has_extensions()));
        EXPECT_TRUE((registry.get_extensions().empty()));
    
}

TEST(HttpExtensionRegistry, add_extension_registers_it_in_order_and_skips_a_null_pointer)
{
        HttpExtensionRegistry registry;
        registry.add_extension(std::make_shared<RecordingExtension>("first"));
        registry.add_extension(nullptr);
        registry.add_extension(std::make_shared<RecordingExtension>("second"));

        EXPECT_TRUE((registry.has_extensions()));
        EXPECT_TRUE((registry.get_extensions().size() == 2U));
        EXPECT_TRUE((registry.get_extensions()[0]->name() == "first"));
        EXPECT_TRUE((registry.get_extensions()[1]->name() == "second"));
    
}

TEST(HttpExtensionRegistry, for_each_invokes_the_functor_on_every_registered_extension_in_order)
{
        HttpExtensionRegistry registry;
        registry.add_extension(std::make_shared<RecordingExtension>("a"));
        registry.add_extension(std::make_shared<RecordingExtension>("b"));

        std::vector<std::string> visited;
        registry.for_each(
            [&](auto& extension)
            {
                visited.emplace_back(extension->name());
            }
        );

        EXPECT_TRUE((visited.size() == 2U));
        EXPECT_TRUE((visited[0] == "a"));
        EXPECT_TRUE((visited[1] == "b"));
    
}

TEST(HttpExtensionRegistry, for_each_is_a_zero_iteration_no_op_on_an_empty_registry)
{
        HttpExtensionRegistry registry;

        int calls = 0;
        registry.for_each(
            [&](auto&)
            {
                ++calls;
            }
        );

        EXPECT_TRUE((calls == 0));
    
}

TEST(HttpExtensionRegistry, hooks_fire_through_the_registry_against_the_concrete_extension_s_state)
{
        HttpExtensionRegistry registry;
        auto extension = std::make_shared<RecordingExtension>("tracker");
        registry.add_extension(extension);

        registry.for_each(
            [](auto& ext)
            {
                ext->on_connection_open();
            }
        );
        registry.for_each(
            [](auto& ext)
            {
                ext->on_stream_open(11);
            }
        );

        EXPECT_TRUE((extension->get_connection_open_count() == 1));
        EXPECT_TRUE((extension->get_last_stream_opened() == 11U));
    
}

TEST(HttpExtensionRegistry, default_hook_implementations_on_the_base_class_are_inert_no_ops)
{
        RecordingExtension extension{"noop"};

        EXPECT_NO_THROW(([&]
            {
                extension.on_connection_close(0);
                extension.on_ping(true);
                extension.on_window_update(0, 100);
                extension.on_settings_ack();
                extension.on_stream_reset(1, 8);
                extension.on_stream_close(1);
            }()));
    
}

} // namespace io::layer::http2::tests

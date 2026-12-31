#include <gtest/gtest.h>

import std;
import io_base_engine;
import io_base_leverage;
import io_buffering;
import shared;
import interfaces;
import telemetry;
import error;

namespace io::base::flow::async::receiver_async_tests {


// Satisfies interfaces::io::AsyncReceivable<MockAsyncWorker, socket::SocketStatus, std::byte*>
// (async_receive()) plus every other member Receiver's body actually calls (get_fd/attach/
// detach/async_close/async_read). async_read() stashes its callback instead of firing it so
// tests can drive completion (success/error) deterministically.
class MockAsyncWorker
{
public:
    [[nodiscard]] int get_fd() const noexcept
    {
        return m_fd;
    }

    void attach() noexcept
    {
        ++m_attach_count;
    }

    void detach() noexcept
    {
        ++m_detach_count;
    }

    void async_close() noexcept
    {
        ++m_close_count;
    }

    // What Receiver::arm_read() actually calls.
    void async_read(
        std::byte* buf,
        unsigned nbytes,
        long long /*offset*/,
        std::move_only_function<void(int)> callback
    )
    {
        ++m_async_read_count;
        m_last_buf = buf;
        m_last_nbytes = nbytes;
        m_read_callback = std::move(callback);
    }

    // Only here to satisfy the class template's AsyncReceivable requirement — Receiver's body
    // never actually calls this (it calls async_read() above instead).
    void async_receive(
        std::byte*,
        std::size_t,
        interfaces::io::IoCallback<socket::SocketStatus>
    ) noexcept
    {
    }

    int m_fd{7};
    int m_attach_count{0};
    int m_detach_count{0};
    int m_close_count{0};
    int m_async_read_count{0};
    std::byte* m_last_buf{nullptr};
    unsigned m_last_nbytes{0};
    std::move_only_function<void(int)> m_read_callback;
};

class MockHandlerInterface final : public shared::HandlerInterface
{
public:
    void schedule(std::uint32_t) override
    {
        ++m_schedule_count;
    }

    void deschedule(std::uint32_t) override
    {
        ++m_deschedule_count;
    }

    void release(std::uint32_t) override
    {
        ++m_release_count;
    }

    int m_schedule_count{0};
    int m_deschedule_count{0};
    int m_release_count{0};
};

using TestReceiver = Receiver<MockAsyncWorker, socket::SocketStatus>;


TEST(Receiver_async_construction_build, the_no_callback_ctor_doesn_t_attach_and_reports_the_fixed_name)
{
        telemetry::Telemetry telemetry;
        MockAsyncWorker worker;
        TestReceiver receiver{worker, telemetry};

        EXPECT_TRUE((receiver.get_name() == "Receiver - Async"));
        EXPECT_TRUE((worker.m_attach_count == 0));
        EXPECT_TRUE((!receiver.get_stalled()));
    
}

TEST(Receiver_async_construction_build, the_fully_wired_ctor_attaches_immediately)
{
        telemetry::Telemetry telemetry;
        MockAsyncWorker worker;
        TestReceiver receiver{worker, [](::io::buffering::BufferReader&) {}, [](int, int) {}, telemetry};

        EXPECT_TRUE((worker.m_attach_count == 1));
    
}

TEST(Receiver_async_construction_build, build_throws_when_neither_callback_is_set)
{
        telemetry::Telemetry telemetry;
        MockAsyncWorker worker;
        TestReceiver receiver{worker, telemetry};

        EXPECT_THROW(([&]
                {
                    receiver.build();
                }()), std::runtime_error);
    
}

TEST(Receiver_async_construction_build, build_throws_when_only_on_read_is_set)
{
        telemetry::Telemetry telemetry;
        MockAsyncWorker worker;
        TestReceiver receiver{worker, telemetry};
        receiver.add_on_read([](::io::buffering::BufferReader&) {});

        EXPECT_THROW(([&]
                {
                    receiver.build();
                }()), std::runtime_error);
    
}

TEST(Receiver_async_construction_build, build_succeeds_and_attaches_once_both_callbacks_are_set)
{
        telemetry::Telemetry telemetry;
        MockAsyncWorker worker;
        TestReceiver receiver{worker, telemetry};
        receiver.add_on_read([](::io::buffering::BufferReader&) {});
        receiver.add_on_error([](int, int) {});

        EXPECT_NO_THROW(([&]
            {
                receiver.build();
            }()));
        EXPECT_TRUE((worker.m_attach_count == 1));
    
}

TEST(Receiver_async_resume_arm_read, resume_arms_an_async_read_and_stays_alive)
{
        telemetry::Telemetry telemetry;
        MockAsyncWorker worker;
        TestReceiver receiver{worker, [](::io::buffering::BufferReader&) {}, [](int, int) {}, telemetry};

        EXPECT_TRUE((receiver.resume()));
        EXPECT_TRUE((worker.m_async_read_count == 1));
        EXPECT_TRUE((worker.m_last_buf != nullptr));
    
}

TEST(Receiver_async_resume_arm_read, a_successful_read_completion_forwards_the_view_to_on_read)
{
        telemetry::Telemetry telemetry;
        MockAsyncWorker worker;
        int read_calls = 0;
        std::size_t last_size = 0;
        TestReceiver receiver{
            worker,
            [&](::io::buffering::BufferReader& view)
            {
                ++read_calls;
                last_size = view.size();
            },
            [](int, int) {}
        , telemetry
        };

        receiver.resume();
        EXPECT_TRUE((worker.m_read_callback != nullptr));
        worker.m_read_callback(42); // simulate 42 bytes landed

        EXPECT_TRUE((read_calls == 1));
        EXPECT_TRUE((last_size == 42));
        EXPECT_TRUE((!receiver.get_stalled()));
    
}

TEST(Receiver_async_resume_arm_read, a_failed_read_completion_0_marks_fatal_and_routes_to_on_error)
{
        telemetry::Telemetry telemetry;
        MockAsyncWorker worker;
        int error_fd = -1;
        int error_code = 0;
        TestReceiver receiver{
            worker,
            [](::io::buffering::BufferReader&) {},
            [&](int fd, int code)
            {
                error_fd = fd;
                error_code = code;
            }
        , telemetry
        };

        receiver.resume();
        EXPECT_TRUE((worker.m_read_callback != nullptr));
        worker.m_read_callback(-5); // simulate a read error (-errno)

        EXPECT_TRUE((receiver.get_stalled()));
        EXPECT_TRUE((error_fd == worker.get_fd()));
        EXPECT_TRUE((error_code == 5));

        // Once fatal, resume() permanently reports "stop scheduling".
        EXPECT_TRUE((!receiver.resume()));
    
}

TEST(Receiver_async_on_execute_on_released, on_execute_reschedules_while_alive)
{
        telemetry::Telemetry telemetry;
        MockHandlerInterface mock;
        shared::this_handler::current = &mock;
        shared::this_handler::current_id = 3;

        MockAsyncWorker worker;
        TestReceiver receiver{worker, [](::io::buffering::BufferReader&) {}, [](int, int) {}, telemetry};

        auto work = receiver.on_execute();
        work();

        EXPECT_TRUE((mock.m_schedule_count == 1));
        EXPECT_TRUE((worker.m_async_read_count == 1));

        shared::this_handler::current = nullptr;
    
}

TEST(Receiver_async_on_execute_on_released, on_execute_releases_once_fatally_stalled)
{
        telemetry::Telemetry telemetry;
        MockHandlerInterface mock;
        shared::this_handler::current = &mock;
        shared::this_handler::current_id = 3;

        MockAsyncWorker worker;
        TestReceiver receiver{worker, [](::io::buffering::BufferReader&) {}, [](int, int) {}, telemetry};

        receiver.resume();
        worker.m_read_callback(-1); // fatal

        auto work = receiver.on_execute();
        work();

        EXPECT_TRUE((mock.m_release_count == 1));

        shared::this_handler::current = nullptr;
    
}

TEST(Receiver_async_on_execute_on_released, on_released_detaches_and_closes_the_worker)
{
        telemetry::Telemetry telemetry;
        MockAsyncWorker worker;
        TestReceiver receiver{worker, [](::io::buffering::BufferReader&) {}, [](int, int) {}, telemetry};

        auto released = receiver.on_released();
        released();

        EXPECT_TRUE((worker.m_detach_count == 1));
        EXPECT_TRUE((worker.m_close_count == 1));
    
}

TEST(Receiver_async_on_error, a_null_exception_ptr_is_a_no_op)
{
        telemetry::Telemetry telemetry;
        MockAsyncWorker worker;
        int error_calls = 0;
        TestReceiver receiver{
            worker,
            [](::io::buffering::BufferReader&) {},
            [&](int, int)
            {
                ++error_calls;
            }
        , telemetry
        };

        auto handler = receiver.on_error();
        EXPECT_NO_THROW(([&]
            {
                handler(std::exception_ptr{});
            }()));
        EXPECT_TRUE((error_calls == 0));
    
}

// A std::system_error rethrown from an exception_ptr must hit the catch(const
// std::system_error&) clause and route its real error code, not the -1 generic fallback.
TEST(Receiver_async_on_error, a_std_system_error_routes_its_real_error_code)
{
        telemetry::Telemetry telemetry;
        MockAsyncWorker worker;
        int error_code = 0;
        TestReceiver receiver{
            worker,
            [](::io::buffering::BufferReader&) {},
            [&](int, int code)
            {
                error_code = code;
            }
        , telemetry
        };

        auto handler = receiver.on_error();
        auto eptr = std::make_exception_ptr(
            std::system_error{std::make_error_code(std::errc::connection_reset)}
        );
        handler(eptr);

        EXPECT_TRUE((error_code == std::make_error_code(std::errc::connection_reset).value()));
    
}

TEST(Receiver_async_on_error, a_plain_std_exception_routes_as_1)
{
        telemetry::Telemetry telemetry;
        MockAsyncWorker worker;
        int error_code = 0;
        TestReceiver receiver{
            worker,
            [](::io::buffering::BufferReader&) {},
            [&](int, int code)
            {
                error_code = code;
            }
        , telemetry
        };

        auto handler = receiver.on_error();
        handler(std::make_exception_ptr(std::runtime_error{"boom"}));

        EXPECT_TRUE((error_code == -1));
    
}

TEST(Receiver_async_on_error, a_non_std_exception_also_routes_as_1)
{
        telemetry::Telemetry telemetry;
        MockAsyncWorker worker;
        int error_code = 0;
        TestReceiver receiver{
            worker,
            [](::io::buffering::BufferReader&) {},
            [&](int, int code)
            {
                error_code = code;
            }
        , telemetry
        };

        auto handler = receiver.on_error();
        handler(std::make_exception_ptr(42));

        EXPECT_TRUE((error_code == -1));
    
}

TEST(Receiver_async_attach_detach, attach_detach_forward_straight_to_the_worker)
{
        telemetry::Telemetry telemetry;
        MockAsyncWorker worker;
        TestReceiver receiver{worker, telemetry};

        receiver.attach();
        receiver.detach();

        EXPECT_TRUE((worker.m_attach_count == 1));
        EXPECT_TRUE((worker.m_detach_count == 1));
    
}

} // namespace io::base::flow::async::receiver_async_tests

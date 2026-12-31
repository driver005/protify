#include <gtest/gtest.h>
#include <arpa/inet.h>
#include <netdb.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <sys/socket.h>
#include <sys/types.h>

import std;
import io_base_engine;
import io_base_leverage;
import io_buffering;
import shared;
import interfaces;
import telemetry;
import error;

namespace io::base::socket::tests {


// SSLAutoInitializer is a static-initializer-only class with no meaningfully-callable public
// API in isolation. Socket<Protocol, RootSocket> genuinely needs a live OS socket/fd (and often
// a live TLS/QUIC handshake) to do anything meaningful — neither is unit-testable without real
// I/O, skipped here. AddressInfo, Endpoint, SocketStatus, and the plain enums below are pure
// value types / parsing logic with no I/O involved, so those are covered for real. Endpoint's
// error paths (unparsable "host:port" strings, null/unsupported-family sockaddr) all route
// through telemetry::fatal, which aborts the process per this codebase's logger convention —
// those paths are intentionally not exercised here.

TEST(AddressInfo, starts_zero_sized)
{
        AddressInfo info;
        EXPECT_TRUE((info.get_size() == 0));
    
}

TEST(AddressInfo, set_stores_both_the_address_bytes_and_the_size)
{
        AddressInfo info;
        sockaddr_storage storage{};
        storage.ss_family = AF_INET;
        socklen_t size = sizeof(sockaddr_in);

        info.set(storage, size);

        EXPECT_TRUE((info.get_size() == sizeof(sockaddr_in)));
        EXPECT_TRUE((info.get_data().ss_family == AF_INET));
    
}

TEST(AddressInfo, set_data_and_set_size_update_independently)
{
        AddressInfo info;
        sockaddr_storage storage{};
        storage.ss_family = AF_INET6;

        info.set_data(storage);
        EXPECT_TRUE((info.get_data().ss_family == AF_INET6));
        EXPECT_TRUE((info.get_size() == 0));

        info.set_size(128);
        EXPECT_TRUE((info.get_size() == 128));
        EXPECT_TRUE((info.get_data().ss_family == AF_INET6));
    
}

TEST(Endpoint, address_port_ctor_stores_both_verbatim)
{
        telemetry::Telemetry telemetry;
        Endpoint endpoint{"example.com", 8'080, telemetry};

        EXPECT_TRUE((endpoint.get_address() == "example.com"));
        EXPECT_TRUE((endpoint.get_port() == 8'080));
    
}

TEST(Endpoint, default_ctor_is_empty_address_port_0)
{
        telemetry::Telemetry telemetry;
        Endpoint endpoint{telemetry};

        EXPECT_TRUE((endpoint.get_address().empty()));
        EXPECT_TRUE((endpoint.get_port() == 0));
    
}

TEST(Endpoint, host_port_string_ctor_splits_on_the_last_colon)
{
        telemetry::Telemetry telemetry;
        Endpoint endpoint{"example.com:443", telemetry};

        EXPECT_TRUE((endpoint.get_address() == "example.com"));
        EXPECT_TRUE((endpoint.get_port() == 443));
    
}

TEST(Endpoint, to_string_re_joins_address_and_port)
{
        telemetry::Telemetry telemetry;
        Endpoint endpoint{"127.0.0.1", 9'000, telemetry};

        EXPECT_TRUE((endpoint.to_string() == "127.0.0.1:9000"));
    
}

TEST(Endpoint, sockaddr_in_ctor_decodes_an_IPv4_address_and_port)
{
        sockaddr_in addr{};
        addr.sin_family = AF_INET;
        addr.sin_port = htons(4'242);
        addr.sin_addr.s_addr = htonl(0x7F'00'00'01); // 127.0.0.1

        telemetry::Telemetry telemetry;
        Endpoint endpoint{reinterpret_cast<const sockaddr*>(&addr), telemetry};

        EXPECT_TRUE((endpoint.get_address() == "127.0.0.1"));
        EXPECT_TRUE((endpoint.get_port() == 4'242));
    
}

TEST(Endpoint, sockaddr_in6_ctor_decodes_an_IPv6_address_and_port)
{
        sockaddr_in6 addr{};
        addr.sin6_family = AF_INET6;
        addr.sin6_port = htons(9'999);
        addr.sin6_addr.s6_addr[15] = 1; // ::1

        telemetry::Telemetry telemetry;
        Endpoint endpoint{reinterpret_cast<const sockaddr*>(&addr), telemetry};

        EXPECT_TRUE((endpoint.get_address() == "::1"));
        EXPECT_TRUE((endpoint.get_port() == 9'999));
    
}

TEST(SocketStatus, default_is_pessimistic_ERRORED_falsy)
{
        SocketStatus status;

        EXPECT_TRUE((status.is_errored()));
        EXPECT_TRUE((not status));
        EXPECT_TRUE((status.get_error_code() == 0));
    
}

TEST(SocketStatus, bool_ctor_maps_true_false_to_VALID_ERRORED)
{
        SocketStatus valid{true};
        SocketStatus errored{false};

        EXPECT_TRUE((valid.is_valid()));
        EXPECT_TRUE((bool(valid)));
        EXPECT_TRUE((errored.is_errored()));
        EXPECT_TRUE((not errored));
    
}

TEST(SocketStatus, VALUES_ctor_wraps_the_exact_status)
{
        SocketStatus timed_out{VALUES::TIMED_OUT};

        EXPECT_TRUE((timed_out.is_timed_out()));
        EXPECT_TRUE((timed_out == VALUES::TIMED_OUT));
        EXPECT_TRUE((timed_out.get_value() == std::to_underlying(VALUES::TIMED_OUT)));
    
}

TEST(SocketStatus, VALUES_error_code_ctor_carries_the_real_error_code)
{
        SocketStatus errored{VALUES::ERRORED, 42};

        EXPECT_TRUE((errored.is_errored()));
        EXPECT_TRUE((errored.get_error_code() == 42));
    
}

TEST(SocketStatus, would_have_blocked_only_fires_for_its_own_state)
{
        SocketStatus would_block{VALUES::NON_BLOCKING_WOULD_HAVE_BLOCKED};

        EXPECT_TRUE((would_block.would_have_blocked()));
        EXPECT_TRUE((not would_block.is_timed_out()));
        EXPECT_TRUE((not would_block.is_cleanly_disconnected()));
    
}

TEST(SocketStatus, is_cleanly_disconnected_only_fires_for_its_own_state)
{
        SocketStatus disconnected{VALUES::CLEANLY_DISCONNECTED};

        EXPECT_TRUE((disconnected.is_cleanly_disconnected()));
        EXPECT_TRUE((not disconnected.is_valid()));
    
}

TEST(SocketStatus, get_status_returns_the_wrapped_VALUES_tag)
{
        SocketStatus status{VALUES::VALID};

        EXPECT_TRUE((status.get_status() == VALUES::VALID));
    
}

TEST(WaitMode, WaitModeInfo_is_waiting_is_true_only_for_WAIT_FOR_WHOLE_MESSAGE)
{
        EXPECT_TRUE((WaitModeInfo::is_waiting(WaitMode::WAIT_FOR_WHOLE_MESSAGE)));
        EXPECT_TRUE((not WaitModeInfo::is_waiting(WaitMode::AS_SOON_AS_ARRIVED)));
    
}

TEST(socket_enums, Protocol_values_are_stable)
{
        EXPECT_TRUE((std::to_underlying(Protocol::TCP) == 0));
        EXPECT_TRUE((std::to_underlying(Protocol::UDP) == 1));
        EXPECT_TRUE((std::to_underlying(Protocol::TLS) == 2));
        EXPECT_TRUE((std::to_underlying(Protocol::QUIC) == 3));
    
}

TEST(socket_enums, Event_flags_are_distinct_single_bits)
{
        EXPECT_TRUE((std::to_underlying(Event::READ) == 0x1));
        EXPECT_TRUE((std::to_underlying(Event::WRITE) == 0x2));
        EXPECT_TRUE((std::to_underlying(Event::EXCEPT) == 0x4));
    
}

} // namespace io::base::socket::tests

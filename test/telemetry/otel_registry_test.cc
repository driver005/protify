#include <gtest/gtest.h>

import std;
import interfaces;
import telemetry;

using namespace telemetry;

TEST(TelemetryOtel, SignalsAndTraceparentAreNoexceptWithoutSdk)
{
    Telemetry telemetry;
    auto span = telemetry.span("test.span");
    span.set_attribute("key", std::int64_t{1});
    span.add_event("test.event");
    span.set_status(interfaces::SpanStatus::OK);
    span.end();

    telemetry.counter("test.counter", 1.0);
    telemetry.histogram("test.histogram", 1.5);
    telemetry.event("test.event", {{"key", "value"}});

    const auto parsed = telemetry.parse_traceparent(
        "00-4bf92f3577b34da6a3ce929d0e0e4736-00f067aa0ba902b7-01"
    );
    ASSERT_TRUE(parsed.has_value());
    EXPECT_EQ(
        telemetry.format_traceparent(*parsed),
        "00-4bf92f3577b34da6a3ce929d0e0e4736-00f067aa0ba902b7-01"
    );
}

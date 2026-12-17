export module span:new_span;

import std;
import interfaces;

export namespace telemetry {

/** @brief Built context and per-provider spans for one new logical span. */
struct NewSpan
{
    interfaces::SpanContext ctx;
    std::vector<std::shared_ptr<interfaces::ISpan>> spans;
};

} // namespace telemetry

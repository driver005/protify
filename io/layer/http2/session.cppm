module;
// TODO: Remove if std module is fixed i can not switch to libc++ for now so this is really killing
// me
#include <ranges>
#include <variant>

export module io_layer_http2:session;

import std;
import io_types;
import io_base_compressions;
import io_buffering;
import core_events;
import core_logger;
import shared;
import interfaces;
import :extension;
import :request;
import :response;
import :settings;
import :stream;

export namespace io::layer::http2 {

class Session
{
public:
    /**
     * @brief Spins up a fresh HTTP/2 session — local/remote `Settings` both start at spec
     * defaults, `m_last_client_stream_id` starts at 1 so the first client-initiated stream
     * lands on the correct odd id 3 (next_client_stream() bumps by 2 before use), and the
     * connection-level `Stream<false>` gets wired to the same settings pair everything else
     * shares.
     * @param send_callback callback the session uses to push bytes out to the transport.
     * @param close_callback callback the session calls to tear the connection down.
     * @param extension_registry the process's one `HttpExtensionRegistry` — stored by reference
     * (must outlive this session) and handed down to every `Stream`/`Handshake` call that needs
     * to check for a registered `IHttpExtension`. An empty registry (no extension plugin
     * configured) makes every one of those calls a no-op, same as before this mechanism existed.
     * @param dispatch request/response dispatch hook, fired once a stream's remote side is
     * done sending.
     */
    explicit Session(
        ::shared::SendCallback send_callback,
        ::shared::CloseCallback close_callback,
        HttpExtensionRegistry& extension_registry,
        interfaces::io::ReceiveDispatchFn dispatch = {},
        bool is_server = true
    ) :
        m_connection_stream{m_local_settings, m_remote_settings},
        m_is_server{is_server},
        m_submiter{std::move(send_callback)},
        m_closer{std::move(close_callback)},
        m_safe_header{std::nullopt},
        m_dispatch{std::move(dispatch)},
        m_extension_registry{extension_registry}
    {

        // A new connection just opened — notify every extension.
        m_extension_registry.get().for_each(
            [](auto& extension)
            {
                extension->on_connection_open();
            }
        );
    }

    /**
     * @brief Grabs the extension registry this session was constructed with — `ServerFlow`/
     * `ClientFlow` read this back to hand the same registry to `Handshake::process()`, since
     * `Handshake` doesn't own or construct one itself.
     * @return the extension registry.
     */
    [[nodiscard]] HttpExtensionRegistry& get_extension_registry() noexcept
    {
        return m_extension_registry;
    }

    /**
     * @brief Assigns `request` a fresh client stream id, frames it into HEADERS(+CONTINUATION)
     * bytes, and ships it out.
     * @note The `advance_send()` call right before `send_node()` fires with `Flags::END_STREAM`
     * unconditionally, marked `TODO: check if that is correct?` in the source — meaning every
     * request sent through here gets treated as ending the stream on the send side regardless
     * of whether the request actually has a body still to come. Worth watching if this ever
     * grows streaming-request support.
     * @param request the request to send. Gets its stream id overwritten by this call.
     */
    void send(HttpRequest& request)
    {
        std::lock_guard lock{m_streams_mutex};

        // Grab a fresh odd client stream id and tag the request with it.
        auto& stream = next_client_stream();
        const auto SID = stream.get_stream_id();

        request.set_stream_id(SID);

        // Let every extension observe (and optionally mutate) the request before it's framed.
        m_extension_registry.get().for_each(
            [&](auto& extension)
            {
                extension->on_request_outgoing(SID, request);
            }
        );

        // Pre-size the buffer node up front from the estimated wire size, then encode straight
        // into it.
        auto node =
            ::io::buffering::BufferNode{request.get_size(m_local_settings.get_max_frame_size())};

        node | WriteHttpRequestAdaptor{
                   request,
                   m_encoding_table,
                   m_local_settings.get_max_frame_size()
               };

        core::logger::debug("http2/session", "HEADERS frame size={}", node.get_written());

        // Drive the stream state machine forward for the send side. END_STREAM belongs on this
        // HEADERS frame only when there is no body: with a body, the encoder appends DATA frames
        // and the last one carries END_STREAM, so marking it here too would close the stream
        // before the body and the peer would reset it.
        const bool HAS_BODY = !request.get_body().empty();
        stream.advance_send(
            types::FrameType::HEADERS,
            HAS_BODY ? std::uint8_t{0} : static_cast<std::uint8_t>(types::Flags::END_STREAM)
        );
        if (HAS_BODY) {
            stream.advance_send(
                types::FrameType::DATA,
                static_cast<std::uint8_t>(types::Flags::END_STREAM)
            );
        }

        send_node(std::move(node));
    }

    /**
     * @brief The core read-side state machine — parses one frame header at a time (buffered
     * across calls via `m_safe_header` when a partial header or payload arrives), applies
     * pending remote-settings window deltas once ACKed, then routes the frame to either the
     * connection-level stream (id 0) or a per-stream `Stream<>`, kicking off `response()` if
     * the peer's done sending on that stream.
     * @warning This is a genuine multi-call state machine, not a one-shot parse. `m_safe_header`
     * holds a parsed-but-not-yet-fully-payload-available header across calls — if you're
     * tracing through this expecting one `receive()` call to always fully consume one frame,
     * that's wrong for split reads, which is the entire point of the buffering in the first
     * place. Two early-return points (incomplete header, incomplete payload) are `return`s
     * with zero side effects other than logging, that's expected steady-state, not an error
     * path.
     * @warning `ConnectionError` and `StreamError` get handled very differently here:
     * `ConnectionError` calls `close()`, which tears down the *entire* session (GOAWAY, kills
     * every stream past the given id, invokes `m_closer`). `StreamError` instead sends a
     * targeted RST_STREAM and calls `mark_stream_closed()` for just that one stream — the rest
     * of the connection keeps running. Mixing up which exception type a given violation should
     * throw upstream (in `FrameHeader::validate_*`, `StreamStateMachine::advance`, etc.) has
     * connection-wide blast-radius consequences, not just local ones.
     * @param reader the bytes received off the wire so far — gets consumed incrementally as
     * frames are fully parsed off the front.
     */
    void receive(::io::buffering::BufferReader& reader)
    {
        // Responses are produced on a router contract worker thread while this thread keeps
        // parsing frames, and both sides touch `m_streams`. Recursive because the synchronous
        // reply path (`response()` -> `send()` -> `send_response()`) can re-enter on the same
        // thread.
        std::lock_guard lock{m_streams_mutex};
        try {
            // Drain every fully-buffered frame. The transport hands us one callback per recv(),
            // and one write from the peer routinely carries several frames (SETTINGS +
            // WINDOW_UPDATE + HEADERS); parsing one and bailing leaves the rest parked until a
            // further read event that may never arrive (peer is waiting on the response).
            while (receive_one(reader)) {
            }
        } catch (const error::http::ConnectionError& e) {
            // Connection-wide violation — tear the whole session down via close()/GOAWAY.
            core::logger::warning("http2/session", "connection error: {}", e.what());
            core::events::publish("http2.session.connection_error", {{"error", e.what()}});

            close(e.get_code(), e.get_last_stream_id());
        } catch (const error::http::StreamError& e) {
            // Scoped to one stream — send a targeted RST_STREAM and close just that stream,
            // the rest of the connection keeps running.
            std::array<std::byte, 4> payload{};

            shared_codec::ByteCodec<>::write_big_endian(
                payload,
                std::to_underlying(e.get_code())
            );

            auto frame = FrameBuilder<types::FrameRole::SENDER>{}
                             .add_type(types::FrameType::RST_STREAM)
                             .add_flags(0)
                             .add_stream_id(e.get_stream_id())
                             .add_payload(payload)
                             .build();

            core::logger::warning(
                "http2/session",
                "stream {} error: {}",
                e.get_stream_id(),
                e.what()
            );
            core::events::publish(
                "http2.session.stream_error",
                {{"stream_id", std::to_string(e.get_stream_id())}, {"error", e.what()}}
            );

            send_frame(frame);
            mark_stream_closed(e.get_stream_id());
        }
    }

private:
    /**
     * @brief Parses at most one frame off `reader`.
     * @param reader the buffered inbound bytes, consumed as a frame is completed.
     * @return true if a complete frame was handled (caller should try the next one), false if
     * the buffered bytes don't yet hold a whole header or payload.
     */
    bool receive_one(::io::buffering::BufferReader& reader)
    {
        // No header buffered from a previous partial call — try to parse a fresh one.
        if (!m_safe_header.has_value()) {
                auto header_opt = receive_header(reader);
                // Not enough bytes yet for a full 9-byte header — bail quietly, next call
                // with more bytes will pick back up.
                if (!header_opt.has_value()) {
                    return false;
                }

                auto header = header_opt.value();

                // Reject anything past the GOAWAY threshold we've already advertised.
                if (header.get_stream_id() > m_remote_settings.get_last_stream_id()) {
                    throw error::http::ConnectionError{
                        error::http::Http2ErrorCode::PROTOCOL_ERROR,
                        "Received frame for stream ID above GOAWAY threshold",
                        m_remote_settings.get_last_stream_id()
                    };
                }

                // Remote settings just got ACKed — apply any pending initial-window delta to
                // every live stream's send window, then flip settings to IMPLEMENTED.
                if (m_remote_settings.is_acknowledged()) {
                    if (m_remote_settings.get_delta_window_on_settings() > 0) {
                        for (auto& [id, stream]: m_streams) {
                            core::logger::debug(
                                "http2/session",
                                "stream {} send_window +{}",
                                id,
                                m_remote_settings.get_delta_window_on_settings()
                            );

                            stream->update_send_window(
                                m_remote_settings.get_delta_window_on_settings()
                            );
                        }

                        m_remote_settings.set_delta_window_on_settings(0);
                        core::logger::debug(
                            "http2/session",
                            "remote settings ACK, windows updated"
                        );
                    }

                    m_remote_settings.set_state(SettingsState::IMPLEMENTED);
                }

                // Stash the parsed header across calls until its payload fully arrives too.
                m_safe_header = header_opt;
            }

            // Payload not fully buffered yet either — wait for more bytes, header stays parked
            // in m_safe_header for the next call.
            if (reader.size() < m_safe_header->get_length()) {
                return false;
            }

            // Full frame (header + payload) is available now — pull the header back out and
            // clear the stash so the next receive() starts fresh.
            auto header = m_safe_header.value();
            m_safe_header.reset();

            auto stream_id = header.get_stream_id();

            core::logger::debug(
                "http2/session",
                "frame type={} stream={} len={}",
                header.get_type(),
                stream_id,
                header.get_length()
            );

            // Stream 0 is connection-level (SETTINGS, PING, GOAWAY, ...); anything else routes
            // to its own per-stream Stream<>, kicking off the response once the peer's done
            // sending on that stream.
            if (stream_id == 0) {
                if (auto frm =
                        m_connection_stream.receive(header, reader, m_extension_registry.get());
                    frm.has_value()) {
                    send_frame(frm.value());
                }
            } else {
                // Frames for a stream we already finished or reset are late deliveries — peers
                // legitimately send WINDOW_UPDATE/RST_STREAM alongside or after END_STREAM, and
                // a cancelled request can be racing its own response. RFC 9113 §5.1 allows
                // ignoring them; treating them as a connection error tears down an otherwise
                // healthy keep-alive connection.
                if (auto closed = m_streams.find(stream_id);
                    closed != m_streams.end() && !closed->second) {
                    reader.consume(header.get_length());
                    return true;
                }

                auto& stream = get_or_create_stream(stream_id);
                if (auto reply = stream.receive(header, reader, m_extension_registry.get());
                    reply.has_value()) {
                    send_frame(reply.value());
                }

                // Connection-level window also drains as those bytes land — top it up too,
                // otherwise a single stream's flow-control credit is useless.
                if (m_connection_stream.needs_recv_window_update()) {
                    if (const auto INCREMENT = m_connection_stream.recv_window_increment();
                        INCREMENT != 0) {
                        auto payload =
                            std::views::empty<std::byte> |
                            io::shared_codec::endian::WriteBigEndianAdaptor{INCREMENT} |
                            std::ranges::to<std::vector<std::byte>>();

                        m_connection_stream.apply_recv_window(INCREMENT);
                        send_frame(
                            FrameBuilder<types::FrameRole::SENDER>{}
                                .add_type(types::FrameType::WINDOW_UPDATE)
                                .add_flags(0)
                                .add_stream_id(0)
                                .add_payload(payload)
                                .build()
                        );
                    }
                }

                // `is_remote_done()` stays true for the rest of the stream's life, and peers
                // keep sending WINDOW_UPDATE/RST_STREAM after END_STREAM — dispatching on every
                // such frame runs the handler again and emits a second response for the same
                // stream. Dispatch exactly once.
                if (stream.is_remote_done() && !m_dispatched.contains(stream_id)) {
                    m_dispatched.insert(stream_id);
                    response(stream.get_stream_id());
                }
            }
            return true;
    }

public:
    /**
     * @brief Hands an already-encoded buffer node off to the transport. Thin wrapper, bet —
     * every other send-path in this class eventually funnels down through here (or duplicates
     * the same `m_submiter` call directly).
     * @param node the pre-encoded bytes to submit.
     */
    void send_node(::io::buffering::BufferNode&& node)
    {
        m_submiter(std::move(node));
    }

    /**
     * @brief Encodes a `FrameBuilder` (header + payload, single frame — no chunking, unlike the
     * `WriteFrameClosureAdapter` path used for HEADERS/DATA) and ships it out.
     * @param frame the built frame to encode and send.
     */
    void send_frame(const FrameBuilder<types::FrameRole::SENDER>& frame)
    {
        // Encode header + payload into a single node, no chunking, then hand it to the transport.
        auto size = frame.get_size();
        auto node = std::views::empty<std::byte> |
                    WriteFrameBuilderAdaptor{frame, m_local_settings.get_max_frame_size()} |
                    std::ranges::to<::io::buffering::BufferNode>(size);

        core::logger::debug("http2/session", "sending frame size={}", node.get_written());

        m_submiter(std::move(node));
    }

    /**
     * @brief Tears the whole connection down — sends GOAWAY with `code` and `stream_id`, drops
     * any in-flight partial header, prunes every stream with an id greater than `stream_id`,
     * then invokes the close callback.
     * @warning Streams with id <= `stream_id` are deliberately kept around in `m_streams` after
     * this — GOAWAY semantics say those may still get a response, per RFC 9113 §6.8.
     * @param code the GOAWAY error code to report to the peer.
     * @param stream_id the last stream id the peer should consider as possibly still
     * processed — defaults to 0, meaning "nothing more, full stop."
     */
    void close(error::http::Http2ErrorCode code, std::uint32_t stream_id = 0)
    {
        std::lock_guard lock{m_streams_mutex};

        // Notify every extension the connection is going down (seam for releasing any
        // per-connection state). No-op if no extensions are registered.
        m_extension_registry.get().for_each(
            [&](auto& extension)
            {
                extension->on_connection_close(std::to_underlying(code));
            }
        );

        send_goaway(code, stream_id);

        // Drop any in-flight partial header — nothing's going to finish parsing it now.
        m_safe_header.reset();

        // Prune every stream past the announced last-stream-id; streams at or below it are
        // deliberately kept, per RFC 9113 §6.8 they may still get a response.
        std::erase_if(
            m_streams,
            [stream_id](const auto& entry)
            {
                return entry.first > stream_id;
            }
        );

        m_closer();
    }

    /**
     * @brief Checks whether every stream on this session has finished.
     * @return true if no active streams remain.
     */
    [[nodiscard]] bool is_idle() const noexcept
    {
        std::lock_guard lock{m_streams_mutex};
        return m_streams.empty();
    }

    /**
     * @brief Grabs the most recently assigned client-initiated stream id. Bet, plain getter.
     * @return the last client stream id handed out by `next_client_stream()`.
     */
    [[nodiscard]] std::uint32_t get_last_client_stream_id() const noexcept
    {
        return m_last_client_stream_id;
    }

    /**
     * @brief Grabs the local settings, read-only. Lowkey just a getter.
     * @return the local `Settings`.
     */
    [[nodiscard]] const Settings& get_local_settings() const noexcept
    {
        return m_local_settings;
    }

    /**
     * @brief Grabs the local settings, mutable — used by `Handshake` to read the max frame size
     * while wiring up the initial SETTINGS exchange.
     * @return the local `Settings`.
     */
    Settings& get_local_settings() noexcept
    {
        return m_local_settings;
    }

private:
    /**
     * @brief Runs the registered dispatch handler for a stream whose remote side is done
     * sending, defaults the response to NOT_FOUND up front (so an unhandled route/exception
     * still gets a real HTTP status instead of nothing), then encodes and sends whatever the
     * handler produced.
     * @warning Any exception the dispatch handler throws gets caught and downgraded to a plain
     * INTERNAL_SERVER_ERROR status — the actual exception details only make it as far as the
     * logger, never back to the peer. If you're debugging a handler that's misbehaving, check
     * the logs, not the wire response, that's where the real error went.
     * @param stream_id the stream to respond on — must already exist in `m_streams`, this uses
     * `.at()` which throws `std::out_of_range` on a bad id (uncaught here).
     */
    void response(std::uint32_t stream_id)
    {
        auto it = m_streams.find(stream_id);
        // The stream can already be gone by the time the remote side finishes — nothing sane to
        // dispatch against.
        if (it == m_streams.end() || !it->second) {
            return;
        }

        auto& stream = *it->second;
        auto& req = stream.get_request();
        auto& res = stream.get_response();

        // Default to NOT_FOUND up front so an unhandled route still ships a real status — server
        // only. On a client this response was just decoded off the wire and the default would
        // clobber the peer's real status.
        if (m_is_server) {
            res.set_status(interfaces::io::types::Status::NOT_FOUND);
        }

        // The handler runs on a contract worker and holds raw pointers into this stream. Park
        // the id as in-flight so mark_stream_closed() retires the object instead of destroying
        // it underneath the handler when the peer resets the stream mid-request.
        m_inflight.insert(stream_id);

        // Single-shot send callback — the handler decides when the response is ready.
        auto send = [this, stream_id, called = std::make_shared<std::atomic<bool>>(false)]()
        {
            if (called->exchange(true)) {
                return;
            }
            send_response(stream_id);
            erase_inflight(stream_id);
        };

        // Run the registered handler — any exception it throws gets downgraded to a plain 500,
        // details only make it to the logger, never back to the peer. The handler is responsible
        // for calling send(); if it throws before doing so, we send the fallback 500 here.
        try {
            m_dispatch(req, res, std::move(send));
        } catch (const std::exception& e) {
            core::logger::error("http2/session", "handler threw: {}", e.what());
            core::events::publish("http2.session.handler_exception", {{"error", e.what()}});
            res.set_status(interfaces::io::types::Status::INTERNAL_SERVER_ERROR);
            send_response(stream_id);
            erase_inflight(stream_id);
        }
    }

    /// @brief Drops `stream_id` from the in-flight set under the session lock.
    void erase_inflight(std::uint32_t stream_id)
    {
        std::lock_guard lock{m_streams_mutex};
        m_inflight.erase(stream_id);
    }

    /**
     * @brief Encodes and ships the response for `stream_id`. Idempotent — safe to call from the
     * handler's send callback or from the exception fallback path.
     * @param stream_id the stream whose response should be framed and sent.
     */
    void send_response(std::uint32_t stream_id)
    {
        std::lock_guard lock{m_streams_mutex};

        auto it = m_streams.find(stream_id);
        if (it == m_streams.end() || !it->second) {
            // The peer reset/cancelled this stream while the handler was running — dropping the
            // response is the correct outcome, not a crash.
            core::logger::debug(
                "http2/session",
                "stream {} closed before its response was sent, dropping it",
                stream_id
            );
            return;
        }

        auto& stream = *it->second;
        auto& res = stream.get_response();

        // Let every extension observe (and optionally mutate) the response before it's framed.
        m_extension_registry.get().for_each(
            [&](auto& extension)
            {
                extension->on_response_outgoing(stream_id, res);
            }
        );

        // Encode whatever the handler (or the NOT_FOUND/500 fallback) produced and ship it.
        auto node =
            ::io::buffering::BufferNode{res.get_size(m_local_settings.get_max_frame_size())};
        node |
            WriteHttpResponseAdaptor{res, m_encoding_table, m_local_settings.get_max_frame_size()};
        send_node(std::move(node));

        // The response is fully framed and enqueued; this stream is done from our side.
        // Null its entry so `is_idle()` can tell when every connection has finished.
        mark_stream_closed(stream_id);
    }

    /**
     * @brief Advances to the next client-initiated stream id (odd, +2 from the last one used —
     * starting at 1, so the very first stream lands on 3, not 1... actually the very first call
     * lands on `1 + 2 = 3`) and creates the stream for it.
     * @note If a true stream id 1 is ever needed (e.g. for HTTP/1.1 Upgrade-based h2c, which
     * reserves stream 1), this class's starting value of `m_last_client_stream_id = 1` means
     * it's never handed out through this path — first assignable id is 3.
     * @return the freshly created stream for the next client id.
     */
    Stream<>& next_client_stream()
    {
        // Odd client stream ids only, always +2 from the last one handed out.
        m_last_client_stream_id += 2;
        return get_or_create_stream(m_last_client_stream_id);
    }

    /**
     * @brief Looks up an existing stream by id, or creates a fresh one wired to the shared
     * connection-level stream, HPACK tables, and settings if it doesn't exist yet.
     * @warning A stream id that's present in `m_streams` but mapped to a `nullptr` entry means
     * "this stream existed and was explicitly closed" (see `mark_stream_closed()`) — that's
     * treated as a hard `ConnectionError`, not silently re-created. Don't confuse "never seen
     * this id" with "saw it, it's done" — they're different map states and this function reacts
     * to them very differently.
     * @param stream_id the stream id to look up or create. Must be nonzero.
     * @return a reference to the existing or newly-created stream.
     * @throws error::http::ConnectionError if `stream_id` is 0, or if it maps to a
     * previously-closed (nulled) entry.
     */
    Stream<>& get_or_create_stream(const std::uint32_t& stream_id)
    {
        // Guard — stream 0 is reserved for connection-level frames, never a real per-request
        // stream.
        if (stream_id == 0) {
            throw error::http::ConnectionError{
                error::http::Http2ErrorCode::PROTOCOL_ERROR,
                "Stream ID 0 is reserved"
            };
        }

        // Already tracked — either return the live stream or reject a tombstoned (closed) one.
        auto it = m_streams.find(stream_id);
        if (it != m_streams.end()) {
            if (it->second == nullptr) {
                throw error::http::ConnectionError{
                    error::http::Http2ErrorCode::PROTOCOL_ERROR,
                    std::format("Stream ID {} is closed", stream_id),
                    m_remote_settings.get_last_stream_id()
                };
            }
            return *(it->second);
        }

        // First time seeing this id — spin up a fresh stream wired to the shared connection
        // stream, HPACK tables, and settings.
        auto stream = std::make_unique<Stream<>>(
            stream_id,
            m_connection_stream,
            m_decoding_table,
            m_encoding_table,
            m_local_settings,
            m_remote_settings,
            true,
            m_is_server
        );

        auto [new_it, inserted] = m_streams.emplace(stream_id, std::move(stream));
        if (inserted) {
            // A brand-new stream just opened — notify every extension.
            m_extension_registry.get().for_each(
                [&](auto& extension)
                {
                    extension->on_stream_open(stream_id);
                }
            );
        }
        return *(new_it->second);
    }

    /**
     * @brief Builds and sends a GOAWAY frame. Duplicate teardown is guarded at the flow level
     * (`ServerFlow::close`'s `m_closed`).
     * @param code the GOAWAY error code.
     * @param stream_id the last processed stream id.
     */
    void send_goaway(error::http::Http2ErrorCode code, std::uint32_t stream_id)
    {
        auto payload = std::views::empty<std::byte> |
                       io::shared_codec::endian::WriteBigEndianAdaptor{stream_id} |
                       io::shared_codec::endian::WriteBigEndianAdaptor{std::to_underlying(code)} |
                       std::ranges::to<std::vector<std::byte>>();

        auto frame = FrameBuilder<types::FrameRole::SENDER>{}
                         .add_type(types::FrameType::GOAWAY)
                         .add_flags(0)
                         .add_stream_id(0)
                         .add_payload(payload)
                         .build();

        send_frame(frame);

        core::logger::info("http2/session", "GOAWAY sent: {} last_stream={}", code, stream_id);
    }

    /**
     * @brief Tries to parse one frame header (9 bytes) off the front of `target`, no cap,
     * consuming those bytes only if there's enough available.
     * @param target the bytes received so far.
     * @return the parsed header if at least `HEADER_SIZE` bytes were available (and consumed),
     * `std::nullopt` if there's not enough yet — caller's expected to wait for more bytes and
     * retry.
     */
    std::optional<FrameHeader<types::FrameRole::RECEIVER>>
    receive_header(::io::buffering::BufferReader& target)
    {
        // Not enough bytes buffered yet for a full fixed-size header — caller retries later.
        if (target.size() < HEADER_SIZE) {
            core::logger::debug(
                "http2/session",
                "incomplete header expected={} got={}",
                HEADER_SIZE,
                target.size()
            );

            return std::nullopt;
        }

        // Parse the header then advance the reader past those 9 bytes in the same pipeline.
        auto header = target | std::views::take(HEADER_SIZE) |
                      ReadFrameHeaderAdaptor{m_local_settings.get_max_frame_size()} |
                      ::io::buffering::AdvanceReaderAdaptor{target, HEADER_SIZE};

        return header;
    }

    /**
     * @brief Marks a stream as closed without removing its map entry — resets the
     * `unique_ptr` to null rather than erasing the key, so a later lookup for this id in
     * `get_or_create_stream()` finds the tombstone and rejects it instead of silently
     * re-opening a stream that's already been through its full lifecycle.
     * @param stream_id the stream to close. Must be nonzero and must already exist in
     * `m_streams`.
     * @throws error::http::ConnectionError if `stream_id` is 0, or if it isn't found in
     * `m_streams` at all.
     */
    void mark_stream_closed(std::uint32_t stream_id)
    {
        std::lock_guard lock{m_streams_mutex};

        // Guard — same reserved-id rule as get_or_create_stream().
        if (stream_id == 0) {
            throw error::http::ConnectionError{
                error::http::Http2ErrorCode::PROTOCOL_ERROR,
                "Stream ID 0 is reserved"
            };
        }

        auto it = m_streams.find(stream_id);
        if (it == m_streams.end()) {
            throw error::http::ConnectionError{
                error::http::Http2ErrorCode::PROTOCOL_ERROR,
                std::format(
                    "Stream with ID {} was not found and therefor could not be closed / finished",
                    stream_id
                ),
                m_remote_settings.get_last_stream_id()
            };
        }

        // Already tombstoned — the transport/reset path and the response path can both land
        // here for the same stream, that's a no-op, not a protocol violation.
        if (!it->second) {
            return;
        }

        m_closed_streams.insert(stream_id);
        m_dispatched.erase(stream_id);

        if (m_inflight.contains(stream_id)) {
            // A router worker still holds request/response pointers into this stream (the peer
            // reset the stream mid-request). Keep the object alive until the session dies;
            // the null entry still tombstones the id so it can't be re-opened.
            m_retired_streams.push_back(std::move(it->second));
        } else {
            // Reset the unique_ptr to null rather than erasing the map entry — leaves a
            // tombstone so a later lookup rejects the id instead of silently re-opening it.
            it->second.reset();
        }

        // Stream reached teardown — notify every extension.
        m_extension_registry.get().for_each(
            [&](auto& extension)
            {
                extension->on_stream_close(stream_id);
            }
        );
    }

    std::uint32_t m_last_server_stream_id = 0;
    std::uint32_t m_last_client_stream_id = 1;
    // Whether this endpoint is the server — decides which sink inbound HPACK decodes into.
    bool m_is_server{true};
    Settings m_local_settings;
    Settings m_remote_settings;
    std::map<std::uint32_t, std::unique_ptr<Stream<>>> m_streams;
    std::set<std::uint32_t> m_closed_streams;
    // Streams whose handler was still running when the stream closed — kept alive (never
    // destroyed under the worker's request/response pointers) until the session is torn down.
    std::vector<std::unique_ptr<Stream<>>> m_retired_streams;
    // Ids currently dispatched to a router worker, see response()/mark_stream_closed().
    std::set<std::uint32_t> m_inflight;
    // Ids whose request was already handed to the router — one dispatch per stream, ever.
    std::set<std::uint32_t> m_dispatched;
    // Serializes the io thread's frame parsing against worker-thread response emission.
    // Recursive: the synchronous reply path re-enters from response() -> send_response().
    mutable std::recursive_mutex m_streams_mutex;
    std::vector<std::uint8_t> m_header_buffer;
    codec::hpack::HPackTable m_decoding_table;
    codec::hpack::HPackTable m_encoding_table;
    Stream<false> m_connection_stream;
    ::shared::SendCallback m_submiter;
    ::shared::CloseCallback m_closer;
    std::optional<FrameHeader<types::FrameRole::RECEIVER>> m_safe_header;
    interfaces::io::ReceiveDispatchFn m_dispatch;
    std::reference_wrapper<HttpExtensionRegistry> m_extension_registry;
};

} // namespace io::layer::http2

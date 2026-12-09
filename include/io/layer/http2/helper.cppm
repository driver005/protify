export module io_layer_http2:helper;

import std;
import io_types;
import :frame;

export namespace io::layer::http2 {

class StreamStateMachine
{
public:
    /**
     * @brief Builds a state machine for one stream, starting IDLE per RFC 9113 §5.1.
     * @param stream_id the stream id this machine tracks state for.
     */
    explicit StreamStateMachine(std::uint32_t stream_id) :
        m_id{stream_id}
    {
    }

    /**
     * @brief Applies one RFC 9113 §5.1 transition, or throws if the frame is illegal here.
     * @warning PRIORITY and CONTINUATION never transition; RST_STREAM always jumps to CLOSED.
     * @warning Half-closed handlers hinge on `is_local`; wrong-direction data throws `StreamError`.
     * @param TYPE the frame type driving this transition.
     * @param FLAGS the frame's raw flags byte — only END_STREAM is inspected here.
     * @param is_local true if this frame is being sent by us, false if received from the peer.
     * @return the stream's new state (often unchanged, e.g. staying OPEN).
     * @throws error::http::ConnectionError for illegal frames on IDLE/RESERVED/CLOSED.
     * @throws error::http::StreamError for DATA/HEADERS against a half-closed direction.
     */
    types::StreamState
    advance(const types::FrameType& TYPE, const std::uint8_t& FLAGS, bool is_local)
    {
        const bool END_STREAM = (FLAGS & types::Flags::END_STREAM) != 0;

        // PRIORITY and CONTINUATION do not drive state transitions (§5.1).
        // RST_STREAM always moves to Closed regardless of current state.
        if (TYPE == types::FrameType::PRIORITY) {
            return m_state;
        }

        if (TYPE == types::FrameType::RST_STREAM) {
            require_not_idle(TYPE);
            return apply(types::StreamState::CLOSED);
        }

        // Everything past here is the per-current-state transition table — RFC 9113 §5.1's
        // diagram translated straight into a switch, one handler method per state below.
        switch (m_state) {
            case types::StreamState::IDLE:
                return handle_idle(TYPE, END_STREAM, is_local);
            case types::StreamState::OPEN:
                return handle_open(END_STREAM, is_local);
            case types::StreamState::HALF_CLOSED_LOCAL:
                return handle_half_closed_local(TYPE, END_STREAM, is_local);
            case types::StreamState::HALF_CLOSED_REMOTE:
                return handle_half_closed_remote(TYPE, END_STREAM, is_local);
            case types::StreamState::RESERVED_LOCAL:
                return handle_reserved_local(TYPE, is_local);
            case types::StreamState::RESERVED_REMOTE:
                return handle_reserved_remote(TYPE, is_local);
            case types::StreamState::CLOSED:
                return handle_closed(TYPE, is_local);
        }
    }

    /**
     * @brief Returns the current stream state.
     * @return the stream's current state.
     */
    [[nodiscard]] const types::StreamState& get_state() const noexcept
    {
        return m_state;
    }

    /**
     * @brief Returns the stream id this machine tracks.
     * @return the stream id.
     */
    [[nodiscard]] const std::uint32_t& id() const noexcept
    {
        return m_id;
    }

    /**
     * @brief Whether both directions are still open.
     * @return true if the state is exactly OPEN.
     */
    [[nodiscard]] bool is_open() const noexcept
    {
        return m_state == types::StreamState::OPEN;
    }

    /**
     * @brief Whether our send direction is still alive.
     * @return true if OPEN or HALF_CLOSED_REMOTE.
     */
    [[nodiscard]] bool can_send_data() const noexcept
    {
        return m_state == types::StreamState::OPEN ||
               m_state == types::StreamState::HALF_CLOSED_REMOTE;
    }

    /**
     * @brief Whether the peer's send direction is still alive.
     * @return true if OPEN or HALF_CLOSED_LOCAL.
     */
    [[nodiscard]] bool can_receive_data() const noexcept
    {
        return m_state == types::StreamState::OPEN ||
               m_state == types::StreamState::HALF_CLOSED_LOCAL;
    }

    /**
     * @brief Terminal state check.
     * @return true if the state is CLOSED.
     */
    [[nodiscard]] bool is_closed() const noexcept
    {
        return m_state == types::StreamState::CLOSED;
    }

private:
    /**
     * @brief Stores `next` and returns it — the one funnel every mutation goes through.
     * @param next the state to transition into.
     * @return `next`, echoed back after being stored.
     */
    types::StreamState apply(types::StreamState next) noexcept
    {
        m_state = next;
        return m_state;
    }

    /**
     * @brief IDLE handler: HEADERS opens (or half-closes), PUSH_PROMISE reserves, rest throws.
     * @param TYPE the frame type driving this transition.
     * @param end_stream whether the frame carried END_STREAM.
     * @param is_local true if this frame is being sent by us, false if received from the peer.
     * @return the stream's new state.
     * @throws error::http::ConnectionError for anything other than HEADERS/PUSH_PROMISE.
     */
    types::StreamState handle_idle(const types::FrameType& TYPE, bool end_stream, bool is_local)
    {
        if (TYPE == types::FrameType::HEADERS) {
            // Sending or receiving HEADERS opens the stream.
            // If END_STREAM is also set, jump straight to half-closed.
            if (end_stream) {
                return apply(
                    is_local ? types::StreamState::HALF_CLOSED_LOCAL
                             : types::StreamState::HALF_CLOSED_REMOTE
                );
            }
            return apply(types::StreamState::OPEN);
        }
        if (TYPE == types::FrameType::PUSH_PROMISE) {
            // PUSH_PROMISE transitions the *promised* (this) stream.
            // Sending → ReservedLocal; receiving → ReservedRemote.
            return apply(
                is_local ? types::StreamState::RESERVED_LOCAL : types::StreamState::RESERVED_REMOTE
            );
        }
        // Anything else on an idle stream is a PROTOCOL_ERROR (§5.1).
        throw error::http::ConnectionError(
            error::http::Http2ErrorCode::PROTOCOL_ERROR,
            std::format("FrameBuilder type `{}` received on idle stream", TYPE),
            m_id
        );
    }

    /**
     * @brief OPEN handler: END_STREAM half-closes toward the sender, else state stands pat.
     * @param end_stream whether the frame carried END_STREAM.
     * @param is_local true if this frame is being sent by us, false if received from the peer.
     * @return the stream's new state.
     */
    types::StreamState handle_open(bool end_stream, bool is_local)
    {
        // END_STREAM on an open stream half-closes it — direction depends on who sent it.
        if (end_stream) {
            return apply(
                is_local ? types::StreamState::HALF_CLOSED_LOCAL
                         : types::StreamState::HALF_CLOSED_REMOTE
            );
        }
        // No END_STREAM — nothing to do, still fully open.
        return m_state; // stays Open
    }

    /**
     * @brief HALF_CLOSED_LOCAL handler: we must not send DATA/HEADERS; peer END_STREAM closes.
     * @param TYPE the frame type driving this transition.
     * @param end_stream whether the frame carried END_STREAM.
     * @param is_local true if this frame is being sent by us, false if received from the peer.
     * @return the stream's new state.
     * @throws error::http::StreamError if we try to send DATA/HEADERS while half-closed-local.
     */
    types::StreamState
    handle_half_closed_local(const types::FrameType& TYPE, bool end_stream, bool is_local)
    {
        if (is_local) {
            // We must not send data or headers frames on a half-closed-local
            // stream (WINDOW_UPDATE and RST_STREAM are handled above / below).
            if (TYPE == types::FrameType::DATA || TYPE == types::FrameType::HEADERS) {
                throw error::http::StreamError(
                    m_id,
                    error::http::Http2ErrorCode::STREAM_CLOSED,
                    "Cannot send DATA/HEADERS on half-closed (local) stream"
                );
            }
        } else {
            // Receiving END_STREAM closes the stream.
            if (end_stream) {
                return apply(types::StreamState::CLOSED);
            }
        }
        return m_state;
    }

    /**
     * @brief HALF_CLOSED_REMOTE handler: peer must not send DATA/HEADERS; our END_STREAM closes.
     * @param TYPE the frame type driving this transition.
     * @param end_stream whether the frame carried END_STREAM.
     * @param is_local true if this frame is being sent by us, false if received from the peer.
     * @return the stream's new state.
     * @throws error::http::StreamError if the peer sends DATA/HEADERS while half-closed-remote.
     */
    types::StreamState
    handle_half_closed_remote(const types::FrameType& TYPE, bool end_stream, bool is_local)
    {
        if (!is_local) {
            // Peer must not send DATA or HEADERS on a half-closed-remote stream.
            if (TYPE == types::FrameType::DATA || TYPE == types::FrameType::HEADERS) {
                throw error::http::StreamError(
                    m_id,
                    error::http::Http2ErrorCode::STREAM_CLOSED,
                    "Received DATA/HEADERS on half-closed (remote) stream"
                );
            }
        } else {
            // Sending END_STREAM closes the stream.
            if (end_stream) {
                return apply(types::StreamState::CLOSED);
            }
        }
        return m_state;
    }

    /**
     * @brief RESERVED_LOCAL handler: our HEADERS moves to half-closed-remote, peer may poke.
     * @param TYPE the frame type driving this transition.
     * @param is_local true if this frame is being sent by us, false if received from the peer.
     * @return the stream's new state.
     * @throws error::http::ConnectionError for anything else.
     */
    types::StreamState handle_reserved_local(const types::FrameType& TYPE, bool is_local)
    {
        // We pushed this promise, so we're the one who follows up with the actual HEADERS —
        // that moves it on to half-closed-remote (peer still owes its response).
        if (is_local && TYPE == types::FrameType::HEADERS) {
            return apply(types::StreamState::HALF_CLOSED_REMOTE);
        }
        // Peer's still lowkey allowed to adjust flow-control or bail on the pushed stream.
        if (!is_local &&
            (TYPE == types::FrameType::WINDOW_UPDATE || TYPE == types::FrameType::RST_STREAM)) {
            return m_state; // peer may send these
        }
        // Anything else here is off-script for a reserved-local stream.
        throw error::http::ConnectionError(
            error::http::Http2ErrorCode::PROTOCOL_ERROR,
            std::format("Illegal frame type `{}` on reserved (local) stream", TYPE),
            m_id
        );
    }

    /**
     * @brief RESERVED_REMOTE handler: peer HEADERS moves to half-closed-local, we may poke.
     * @param TYPE the frame type driving this transition.
     * @param is_local true if this frame is being sent by us, false if received from the peer.
     * @return the stream's new state.
     * @throws error::http::ConnectionError for anything else.
     */
    types::StreamState handle_reserved_remote(const types::FrameType& TYPE, bool is_local)
    {
        // Peer pushed this promise and now follows up with HEADERS — moves us to
        // half-closed-local (we still owe the response on our side).
        if (!is_local && TYPE == types::FrameType::HEADERS) {
            return apply(types::StreamState::HALF_CLOSED_LOCAL);
        }
        // We're still allowed to adjust flow-control or cancel the pushed stream ourselves.
        if (is_local &&
            (TYPE == types::FrameType::WINDOW_UPDATE || TYPE == types::FrameType::RST_STREAM)) {
            return m_state;
        }

        // Anything else here is off-script for a reserved-remote stream.
        throw error::http::ConnectionError(
            error::http::Http2ErrorCode::PROTOCOL_ERROR,
            std::format("Illegal frame type `{}` on reserved (remote) stream", TYPE),
            m_id
        );
    }

    /**
     * @brief CLOSED handler: late peer WINDOW_UPDATE/RST_STREAM are tolerated, rest is fatal.
     * @param TYPE the frame type driving this transition.
     * @param is_local true if this frame is being sent by us, false if received from the peer.
     * @return the stream's (unchanged) state.
     * @throws error::http::ConnectionError for DATA/HEADERS or anything else.
     */
    types::StreamState handle_closed(const types::FrameType& TYPE, bool is_local)
    {
        // WINDOW_UPDATE and RST_STREAM may arrive briefly after closure
        // due to race conditions — permit them silently (§5.1).
        if (!is_local &&
            (TYPE == types::FrameType::WINDOW_UPDATE || TYPE == types::FrameType::RST_STREAM)) {
            return m_state;
        }

        // DATA or HEADERS on a closed stream → connection error
        if (!is_local && (TYPE == types::FrameType::DATA || TYPE == types::FrameType::HEADERS)) {
            throw error::http::ConnectionError(
                error::http::Http2ErrorCode::STREAM_CLOSED,
                std::format("Received `{}` on closed stream", TYPE),
                m_id
            );
        }
        // Anything else: connection error per §5.1
        throw error::http::ConnectionError(
            error::http::Http2ErrorCode::PROTOCOL_ERROR,
            std::format("FrameBuilder type `{}` received on closed stream", TYPE),
            m_id
        );
    }

    /**
     * @brief Rejects RST_STREAM against a stream that never left IDLE.
     * @param type the frame type to name in the thrown error (always RST_STREAM here).
     * @throws error::http::ConnectionError if the stream is currently IDLE.
     */
    void require_not_idle(types::FrameType type) const
    {
        // Guard clause — an RST_STREAM against a never-opened stream is a protocol violation.
        if (m_state == types::StreamState::IDLE) {
            throw error::http::ConnectionError(
                error::http::Http2ErrorCode::PROTOCOL_ERROR,
                std::format("FrameBuilder type `{}` received on idle stream", type),
                m_id
            );
        }
    }

    std::uint32_t m_id;
    types::StreamState m_state{types::StreamState::IDLE};
};

} // namespace io::layer::http2

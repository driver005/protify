#!/usr/bin/env bash
# Application-level edge cases over the real server with curl --http2.
set -euo pipefail

PORT="${CURL_EDGES_PORT:-18084}"
HOST="127.0.0.1"
BASE="https://${HOST}:${PORT}"

fail() { echo "FAIL: $*" >&2; exit 1; }
pass() { echo "PASS: $*"; }

RUNFILES_ROOT="${TEST_SRCDIR:-${RUNFILES_DIR:-}}"
[[ -n "${RUNFILES_ROOT}" ]] || fail "TEST_SRCDIR / RUNFILES_DIR not set"
WS="${TEST_WORKSPACE:-_main}"

rlocation() {
    local rel="$1"
    [[ -f "${RUNFILES_ROOT}/${WS}/${rel}" ]] && { printf '%s\n' "${RUNFILES_ROOT}/${WS}/${rel}"; return 0; }
    [[ -f "${RUNFILES_ROOT}/${rel}" ]] && { printf '%s\n' "${RUNFILES_ROOT}/${rel}"; return 0; }
    return 1
}

SERVER_BIN="$(rlocation "include/sdk/hello_server")" || fail "hello_server not found"

WORK="${TEST_TMPDIR:-$(mktemp -d)}/curl_edges"
rm -rf "${WORK}"
mkdir -p "${WORK}"
LOG="${WORK}/server.log"
: > "${LOG}"

SERVER_PID=""
cleanup() {
    local rc=$?
    if [[ -n "${SERVER_PID}" ]] && kill -0 "${SERVER_PID}" 2>/dev/null; then
        kill -TERM "${SERVER_PID}" 2>/dev/null || true
        wait "${SERVER_PID}" 2>/dev/null || true
    fi
    if ((rc != 0)); then
        echo "----- server log (tail -60) -----" >&2
        tail -n 60 "${LOG}" >&2 || true
    fi
    return "${rc}"
}
trap cleanup EXIT

cd "${WORK}"

for solib in "${RUNFILES_ROOT}/${WS}"/_solib_* "${RUNFILES_ROOT}"/_solib_*; do
    [[ -d "${solib}" ]] && export LD_LIBRARY_PATH="${solib}${LD_LIBRARY_PATH:+:${LD_LIBRARY_PATH}}"
done

"${SERVER_BIN}" "${HOST}" "${PORT}" >>"${LOG}" 2>&1 &
SERVER_PID=$!

ready=0
for _ in $(seq 1 50); do
    kill -0 "${SERVER_PID}" 2>/dev/null || fail "server exited during startup"
    if curl -sk --http2 --max-time 2 -o /dev/null "${BASE}/" 2>/dev/null; then
        ready=1
        break
    fi
    sleep 0.2
done
((ready == 1)) || fail "server did not answer within 10s"
pass "server up"

check() {
    local expected="$1"; shift
    local actual
    actual="$(curl -sk --http2 -o /dev/null -w '%{http_code}' "$@")"
    [[ "${actual}" == "${expected}" ]] || fail "$* -> ${actual}, expected ${expected}"
}

check 200 "${BASE}/"
check 200 "${BASE}/health"
check 404 "${BASE}/does-not-exist"
check 404 -X POST "${BASE}/health"
check 200 "${BASE}/health?x=1"

body="$(curl -sk --http2 "${BASE}/health")"
[[ "${body}" == '{"status":"ok"}' ]] || fail "health body: ${body}"
pass "status/body edges"

ka="$(curl -sk --http2 -o /dev/null -o /dev/null -o /dev/null -w '%{http_code}\n' \
    "${BASE}/health" "${BASE}/health" "${BASE}/health")"
[[ "${ka}" == $'200\n200\n200' ]] || fail "keep-alive: ${ka}"
pass "keep-alive"

pids=()
for i in 1 2 3 4; do
    (curl -sk --http2 --max-time 10 -o /dev/null "${BASE}/health") &
    pids+=("$!")
done
for pid in "${pids[@]}"; do wait "${pid}"; done
pass "concurrency"

echo "PASS: curl edges complete"

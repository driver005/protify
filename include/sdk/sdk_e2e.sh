#!/usr/bin/env bash
# End-to-end smoke test for the protify SDK: boot hello_server, poke it with curl,
# then run health_client and verify the callback path.
set -euo pipefail

PORT="${SDK_E2E_PORT:-18082}"
HOST="127.0.0.1"
BASE="https://${HOST}:${PORT}"

fail() {
    echo "FAIL: $*" >&2
    exit 1
}

pass() {
    echo "PASS: $*"
}

RUNFILES_ROOT="${TEST_SRCDIR:-${RUNFILES_DIR:-}}"
[[ -n "${RUNFILES_ROOT}" ]] || fail "TEST_SRCDIR / RUNFILES_DIR not set (not running under bazel test?)"
WS="${TEST_WORKSPACE:-_main}"

rlocation() {
    local rel="$1"
    if [[ -f "${RUNFILES_ROOT}/${WS}/${rel}" ]]; then
        printf '%s\n' "${RUNFILES_ROOT}/${WS}/${rel}"
        return 0
    fi
    if [[ -f "${RUNFILES_ROOT}/${rel}" ]]; then
        printf '%s\n' "${RUNFILES_ROOT}/${rel}"
        return 0
    fi
    local manifest="${RUNFILES_MANIFEST_FILE:-${RUNFILES_ROOT}/MANIFEST}"
    if [[ -f "${manifest}" ]]; then
        local line
        line="$(grep -m1 -E "^(${WS}|_main)/${rel} " "${manifest}" || true)"
        if [[ -n "${line}" ]]; then
            printf '%s\n' "${line#* }"
            return 0
        fi
    fi
    return 1
}

SERVER_BIN="$(rlocation "include/sdk/hello_server")" || fail "hello_server binary not found in runfiles"
CLIENT_BIN="$(rlocation "include/sdk/health_client")" || fail "health_client binary not found in runfiles"

WORK="${TEST_TMPDIR:-$(mktemp -d)}/sdk_e2e"
rm -rf "${WORK}"
mkdir -p "${WORK}"
LOG="${WORK}/server.log"
: > "${LOG}"

dump_log() {
    echo "----- server log (tail -80) -----" >&2
    tail -n 80 "${LOG}" >&2 || true
    echo "---------------------------------"
}

SERVER_PID=""
cleanup() {
    local rc=$?
    if [[ -n "${SERVER_PID}" ]] && kill -0 "${SERVER_PID}" 2>/dev/null; then
        kill -TERM "${SERVER_PID}" 2>/dev/null || true
        wait "${SERVER_PID}" 2>/dev/null || true
    fi
    if ((rc != 0)); then
        dump_log
    fi
    return "${rc}"
}
trap cleanup EXIT

cd "${WORK}"

# Bazel-built binaries may carry DT_NEEDED entries for runfiles solib dirs.
for solib in "${RUNFILES_ROOT}/${WS}"/_solib_* "${RUNFILES_ROOT}"/_solib_*; do
    if [[ -d "${solib}" ]]; then
        export LD_LIBRARY_PATH="${solib}${LD_LIBRARY_PATH:+:${LD_LIBRARY_PATH}}"
    fi
done

"${SERVER_BIN}" "${HOST}" "${PORT}" >>"${LOG}" 2>&1 &
SERVER_PID=$!

ready=0
for _ in $(seq 1 50); do
    if ! kill -0 "${SERVER_PID}" 2>/dev/null; then
        fail "server exited during startup (pid ${SERVER_PID})"
    fi
    if curl -sk --http2 --max-time 2 -o /dev/null "${BASE}/health" 2>/dev/null; then
        ready=1
        break
    fi
    sleep 0.2
done
((ready == 1)) || fail "server did not answer ${BASE}/health within 10s"
pass "server is up on ${BASE}"

body="$(curl -sk --http2 -w '|%{http_version}|%{http_code}' "${BASE}/health")"
[[ "${body}" == '{"status":"ok"}|2|200' ]] || fail "GET /health -> '${body}'"
pass "GET /health -> 200 over HTTP/2"

root_body="$(curl -sk --http2 -w '|%{http_version}|%{http_code}' "${BASE}/")"
[[ "${root_body}" == 'hello from protify|2|200' ]] || fail "GET / -> '${root_body}'"
pass "GET / -> 200 over HTTP/2"

client_out="$("${CLIENT_BIN}" "${HOST}" "${PORT}" 2>/dev/null | tail -n 1)"
[[ "${client_out}" == '200 {"status":"ok"}' ]] || fail "health_client -> '${client_out}'"
pass "health_client received 200 {\"status\":\"ok\"}"

kill -TERM "${SERVER_PID}" 2>/dev/null || fail "could not signal server pid ${SERVER_PID}"
set +e
wait "${SERVER_PID}"
server_rc=$?
set -e
SERVER_PID=""
[[ "${server_rc}" -eq 0 ]] || fail "server exit code after SIGTERM was ${server_rc}, expected 0"

if grep -E -n 'Segmentation|Aborted|close\(\) timed out' "${LOG}" >/dev/null; then
    grep -E -n 'Segmentation|Aborted|close\(\) timed out' "${LOG}" >&2 || true
    fail "server log contains a crash/teardown marker"
fi
pass "SIGTERM -> clean exit 0"

echo "PASS: sdk e2e complete"

#!/usr/bin/env bash
# End-to-end test: boot the real plugin host with the HTTP/2 protocol plugin and
# exercise it over TLS with curl. Fails the build on regression, prints the
# server log tail on any failure.
set -euo pipefail

PORT="${HTTP2_E2E_PORT:-18081}"
HOST="127.0.0.1"
BASE="https://${HOST}:${PORT}"

fail() {
    echo "FAIL: $*" >&2
    exit 1
}

pass() {
    echo "PASS: $*"
}

# --------------------------------------------------------------------------
# Runfiles resolution
# --------------------------------------------------------------------------
# Bazel sets RUNFILES_DIR to the runfiles root (which contains the workspace
# directory); TEST_SRCDIR points at the same root. Files live under
# <root>/<workspace>/<repo-relative-path>.
RUNFILES_ROOT="${TEST_SRCDIR:-${RUNFILES_DIR:-}}"
[[ -n "${RUNFILES_ROOT}" ]] || fail "TEST_SRCDIR / RUNFILES_DIR not set (not running under bazel test?)"
WS="${TEST_WORKSPACE:-_main}"

rlocation() {
    local rel="$1"
    if [[ -f "${RUNFILES_ROOT}/${WS}/${rel}" ]]; then
        printf '%s\n' "${RUNFILES_ROOT}/${WS}/${rel}"
        return 0
    fi
    # Tolerate a root that already includes the workspace directory.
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

SERVER_BIN="$(rlocation "include/plugin/example_server")" \
    || fail "server binary not found in runfiles ($RUNFILES_ROOT/$WS/include/plugin/example_server)"
HTTP2_SO="$(rlocation "http2/libhttp2_protocol_plugin.so")" \
    || fail "http2 plugin .so not found in runfiles ($RUNFILES_ROOT/$WS/http2/libhttp2_protocol_plugin.so)"

# --------------------------------------------------------------------------
# Workspace: CWD == TEST_TMPDIR so the server's ./server.crt lands there.
# --------------------------------------------------------------------------
WORK="${TEST_TMPDIR:-$(mktemp -d)}/http2_e2e"
rm -rf "${WORK}"
mkdir -p "${WORK}/plugins"
cp "${HTTP2_SO}" "${WORK}/plugins/"

CERT="${WORK}/server.crt"
KEY="${WORK}/server.key"
openssl req -x509 -newkey rsa:2048 -sha256 -days 2 -nodes \
    -keyout "${KEY}" -out "${CERT}" \
    -subj "/CN=${HOST}" -addext "subjectAltName=IP:${HOST}" \
    >/dev/null 2>&1 || fail "openssl could not mint a dev cert"

CONFIG="${WORK}/config.toml"
cat > "${CONFIG}" <<EOF
[plugins.http2]
type = "protocol"
host = "${HOST}"
port = ${PORT}
cert = "${CERT}"
key = "${KEY}"
EOF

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
# Bazel-built plugin .so files may carry DT_NEEDED entries for dependencies
# staged under runfiles `_solib_*` dirs; copying the plugin out of the tree
# means those must be findable by dlopen.
for solib in "${RUNFILES_ROOT}/${WS}"/_solib_* "${RUNFILES_ROOT}"/_solib_*; do
    if [[ -d "${solib}" ]]; then
        export LD_LIBRARY_PATH="${solib}${LD_LIBRARY_PATH:+:${LD_LIBRARY_PATH}}"
    fi
done
"${SERVER_BIN}" "${WORK}/plugins" "${CONFIG}" >>"${LOG}" 2>&1 &
SERVER_PID=$!

# --------------------------------------------------------------------------
# Wait for readiness (bounded ~10s)
# --------------------------------------------------------------------------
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

# --------------------------------------------------------------------------
# 1. GET /health
# --------------------------------------------------------------------------
health_body="${WORK}/health.body"
health_meta="$(curl -sk --http2 -o "${health_body}" -w '%{http_code} %{http_version}' "${BASE}/health")"
[[ "${health_meta}" == "200 2" ]] || fail "GET /health -> '${health_meta}', expected '200 2' (HTTP/2)"
grep -Fq '"status":"ok"' "${health_body}" || fail "GET /health body missing {\"status\":\"ok\"}: $(cat "${health_body}")"
pass "GET /health -> 200 over HTTP/2, body is {\"status\":\"ok\"}"

# --------------------------------------------------------------------------
# 2. Unknown route -> 404
# --------------------------------------------------------------------------
notfound_code="$(curl -sk --http2 -o /dev/null -w '%{http_code}' "${BASE}/nonexistent")"
[[ "${notfound_code}" == "404" ]] || fail "GET /nonexistent -> ${notfound_code}, expected 404"
pass "GET /nonexistent -> 404"

# --------------------------------------------------------------------------
# 3. Keep-alive: one curl invocation, three URLs, three 200s
# --------------------------------------------------------------------------
ka_codes="$(curl -sk --http2 -o /dev/null -o /dev/null -o /dev/null \
    -w '%{http_code}\n' \
    "${BASE}/health" "${BASE}/health" "${BASE}/health")"
if [[ "${ka_codes}" != $'200\n200\n200' ]]; then
    fail "keep-alive 3x /health -> '${ka_codes}', expected three 200s"
fi
pass "keep-alive: one curl invocation, 3 URLs -> 200/200/200"

# --------------------------------------------------------------------------
# 4. Concurrency: 6 simultaneous curls
# --------------------------------------------------------------------------
conc_dir="${WORK}/concurrent"
mkdir -p "${conc_dir}"
conc_pids=()
for i in 1 2 3 4 5 6; do
    (
        code="$(curl -sk --http2 --max-time 10 -o /dev/null -w '%{http_code}' "${BASE}/health")"
        printf '%s' "${code}" > "${conc_dir}/${i}.code"
    ) &
    conc_pids+=("$!")
done
for pid in "${conc_pids[@]}"; do
    wait "${pid}" || true
done
for i in 1 2 3 4 5 6; do
    code="$(cat "${conc_dir}/${i}.code" 2>/dev/null || echo missing)"
    [[ "${code}" == "200" ]] || fail "concurrent request ${i} -> '${code}', expected 200"
done
pass "concurrent: 6 parallel /health requests -> all 200"

# --------------------------------------------------------------------------
# 7. Graceful shutdown on SIGTERM
# --------------------------------------------------------------------------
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
pass "SIGTERM -> clean exit 0, no crash markers in log"

echo "PASS: http2 e2e complete"

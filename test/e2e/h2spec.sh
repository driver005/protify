#!/usr/bin/env bash
# h2spec conformance run against the real protify server over TLS.
#
# H2SPEC_MODE=report (default): always exits 0, failures stay visible in the log.
# H2SPEC_MODE=enforce: exits with h2spec's status.
set -euo pipefail

PORT="${H2SPEC_PORT:-18083}"
HOST="127.0.0.1"
MODE="${H2SPEC_MODE:-report}"

fail() {
    echo "FAIL: $*" >&2
    exit 1
}

RUNFILES_ROOT="${TEST_SRCDIR:-${RUNFILES_DIR:-}}"
[[ -n "${RUNFILES_ROOT}" ]] || fail "TEST_SRCDIR / RUNFILES_DIR not set"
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

SERVER_BIN="$(rlocation "include/sdk/hello_server")" || fail "hello_server not found in runfiles"
H2SPEC_BIN="$(rlocation "h2spec/h2spec" || rlocation "+http_archive+h2spec/h2spec" || find "${RUNFILES_ROOT}" -type f -name h2spec | head -n1)"
[[ -n "${H2SPEC_BIN}" ]] || fail "h2spec not found in runfiles"

WORK="${TEST_TMPDIR:-$(mktemp -d)}/h2spec"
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
        echo "----- server log (tail -80) -----" >&2
        tail -n 80 "${LOG}" >&2 || true
    fi
    return "${rc}"
}
trap cleanup EXIT

cd "${WORK}"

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
        fail "server exited during startup"
    fi
    if curl -sk --http2 --max-time 2 -o /dev/null "https://${HOST}:${PORT}/" 2>/dev/null; then
        ready=1
        break
    fi
    sleep 0.2
done
((ready == 1)) || fail "server did not answer over HTTP/2 within 10s"

echo "h2spec mode: ${MODE}"
set +e
"${H2SPEC_BIN}" \
    -h "${HOST}" \
    -p "${PORT}" \
    -t \
    -k \
    -S \
    -o 5 \
    -j "${WORK}/h2spec.xml" \
    2>&1 | tee "${WORK}/h2spec.log"
rc=${PIPESTATUS[0]}
set -e

echo "h2spec report: ${WORK}/h2spec.xml"
echo "h2spec exit: ${rc}"

if [[ "${MODE}" == "enforce" ]]; then
    exit "${rc}"
fi

echo "REPORT ONLY: not failing the build on h2spec failures"
exit 0

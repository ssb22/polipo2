#!/bin/sh -eu

TMP_DIR=$(mktemp -d /tmp/polipo-test.XXXXXX)
POLIPO_DIR=$PWD
POLIPO_TEST_DIR=${POLIPO_DIR}/test
LOG_LEVEL=0xFF
TEST_DEBUG=true

cd "$TMP_DIR"
"$TEST_DEBUG" && echo "Sandboxed in ${TMP_DIR}" 1>&2

mkdir "${TMP_DIR}/cache_root"
mkdir "${TMP_DIR}/responses"

fail () {
	echo "FAIL: $1" 1>&2
	echo "Polipo log:"
	cat polipo_log.txt
	echo
	echo "HTTP server log:"
	cat http_log.txt
	exit 1
}

# Start polipo and set POLIPO_PID, POLIPO_PORT and http_proxy
start_polipo () {
	output=$(${POLIPO_TEST_DIR}/sd-launch -l polipo_log.txt ${POLIPO_DIR}/polipo2 -c ${POLIPO_TEST_DIR}/polipo.conf diskCacheRoot=${TMP_DIR}/cache_root logLevel=${LOG_LEVEL}) || fail "sd-launch could not start polipo"
	[ -n "$output" ] || fail "sd-launch printed nothing for polipo"
	export $(echo "$output" | sed s/LAUNCHED_/POLIPO_/g)
	"$TEST_DEBUG" && echo "Polipo started pid=${POLIPO_PID} address=http://localhost:${POLIPO_PORT}/" 1>&2
	export http_proxy=http://localhost:${POLIPO_PORT}/
}

stop_polipo () {
	kill "${POLIPO_PID}"
}

fetch () {
	curl --max-time 15 -fsS -o "${SAVE_LOCATION}" "http://localhost:${HTTP_SERVER_PORT}/" || fail "curl could not fetch through the proxy (port ${POLIPO_PORT})"
}

run_test_case () {
	FILENAME_ROOT=$1
	EXPECTED_REQUESTS_SERVED=$2

	PAYLOAD=${FILENAME_ROOT}.payload
	HEADER=${FILENAME_ROOT}.header
	RESPONSE=${TMP_DIR}/responses/$(basename ${FILENAME_ROOT})
	SAVE_LOCATION=${TMP_DIR}/out/$(basename ${FILENAME_ROOT})

	${TEST_DEBUG} && echo "Running test ${FILENAME_ROOT}"

	mkdir -p $(dirname ${SAVE_LOCATION})

	cat "$HEADER" "$PAYLOAD" > "$RESPONSE"

	# Start http server and set HTTP_SERVER_PID and HTTP_SERVER_PORT
	# The test web server will serve any URL so it doesn't matter which one we
	# choose
	output=$(${POLIPO_TEST_DIR}/sd-launch -l http_config.txt -e http_log.txt ${POLIPO_TEST_DIR}/http-test-webserver "${RESPONSE}") || fail "sd-launch could not start http-test-webserver"
	[ -n "$output" ] || fail "sd-launch printed nothing for http-test-webserver"
	export $(echo "$output" | sed s/LAUNCHED_/HTTP_SERVER_/g)

	start_polipo
	for n in $(seq 1 10)
	do
		fetch
		cmp "${PAYLOAD}" "${SAVE_LOCATION}" || fail "Files don't match"
		rm "${SAVE_LOCATION}"
	done
	stop_polipo

	for n in $(seq 1 10)
	do
		(
			start_polipo
			fetch
			stop_polipo
		)
		cmp "${PAYLOAD}" "${SAVE_LOCATION}" || fail "Files don't match"
		rm "${SAVE_LOCATION}"
	done

	kill "${HTTP_SERVER_PID}"

	unset REQUESTS_SERVED
	i=0
	while [ $i -lt 100 ] && ! grep -q REQUESTS_SERVED http_config.txt 2>/dev/null
	do
		sleep 0.05
		i=$((i+1))
	done
	grep -q REQUESTS_SERVED http_config.txt || fail "http-test-webserver did not report REQUESTS_SERVED"
	export $(grep REQUESTS_SERVED http_config.txt)
	rm http_config.txt
	[ "$REQUESTS_SERVED" = "$EXPECTED_REQUESTS_SERVED" ] || fail "TOO MANY REQUESTS: ${REQUESTS_SERVED}"
}

for HEADER in ${POLIPO_TEST_DIR}/expect_cache/*.header
do
	run_test_case ${HEADER%%.header} 1
done

for HEADER in ${POLIPO_TEST_DIR}/expect_uncached/*.header
do
	run_test_case ${HEADER%%.header} 20
done

rm -R "${TMP_DIR}"
echo SUCCESS


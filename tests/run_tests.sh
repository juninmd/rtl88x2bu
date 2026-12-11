#!/bin/sh
# Host-side tests for the Michael MIC optimization. No kernel headers needed.
set -eu

cd "$(dirname "$0")/.."

CC=${CC:-}
if [ -z "$CC" ]; then
	if command -v cc >/dev/null 2>&1; then
		CC=cc
	elif command -v clang >/dev/null 2>&1; then
		CC=clang
	elif command -v zig >/dev/null 2>&1; then
		CC="zig cc"
	else
		echo "error: no C compiler found (set CC or install cc/clang/zig)" >&2
		exit 1
	fi
fi

# Intentional word splitting: CC may be "zig cc".
# shellcheck disable=SC2086
build() { $CC "$@"; }

out=$(mktemp -d "${TMPDIR:-/tmp}/rtw-mic-tests.XXXXXX")
trap 'rm -rf "$out"' EXIT

common="-std=gnu11 -Wall -Wextra -Werror -I tests/stub -I include"
src="core/rtw_mic.c tests/tkip_mic_test.c"

echo "== correctness (ASan + UBSan) =="
# shellcheck disable=SC2086
build $common -O1 -g -fsanitize=address,undefined \
	-fno-omit-frame-pointer $src -o "$out/test_asan"
"$out/test_asan"

echo "== correctness (optimized) =="
# shellcheck disable=SC2086
build $common -O2 $src -o "$out/test"
"$out/test"

echo "== benchmark =="
# shellcheck disable=SC2086
build $common -O2 -DNDEBUG core/rtw_mic.c tests/tkip_mic_bench.c -o "$out/bench"
"$out/bench"

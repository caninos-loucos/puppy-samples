#!/bin/sh
set -eu
OUT="${TMPDIR:-/tmp}/atb1113_uart_bridge_test.$$"
trap 'rm -f "$OUT"' EXIT HUP INT TERM
${CC:-cc} -std=c99 -Wall -Wextra -Werror -pedantic \
	-o "$OUT" "$(dirname "$0")/test_bridge_core.c"
"$OUT"

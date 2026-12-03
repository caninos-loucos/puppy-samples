#!/bin/sh
set -eu
app=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
lib=$(CDPATH= cd -- "$app/../lib/atb1113" && pwd)
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT HUP INT TERM
python3 -B "$lib/generate_diag.py" "$lib/src/wire/puppy_diag.h" "$tmp/atb_diag_fields.h"
"${CC:-cc}" -std=c99 -Wall -Wextra -Werror -pedantic -g \
  -fsanitize=address,undefined -fno-omit-frame-pointer \
  -I"$app/src" -I"$lib/src" -I"$lib/include" -I"$tmp" -I"$app/tests/fakes" -I"$lib/src/wire" \
  "$lib/src/atb_protocol.c" "$lib/src/wire/puppy_protocol.c" \
  "$app/tests/test_protocol.c" -o "$tmp/test_protocol"
ASAN_OPTIONS=detect_leaks=0 "$tmp/test_protocol"
"${CC:-cc}" -std=c11 -Wall -Wextra -Werror -pedantic -g \
  -fsanitize=address,undefined -fno-omit-frame-pointer \
  -I"$app/tests/fakes" -I"$app/src" -I"$lib/src" -I"$lib/include" -I"$tmp" \
  "$lib/src/atb_uart.c" "$app/tests/test_uart.c" -o "$tmp/test_uart"
ASAN_OPTIONS=detect_leaks=0 "$tmp/test_uart"
python3 -B "$app/tests/gen_diag_names.py" "$lib/src/wire/puppy_diag.h" "$tmp/atb_diag_names.h"
cat > "$tmp/schema.c" <<'C'
#include "atb1113.h"
#define BUILD_ASSERT(c, m) _Static_assert(c, m)
#include "atb_diag_names.h"
#include <assert.h>
#include <string.h>
int main(void) {
    assert(!strcmp(diag_names[0][ATB_D0_FORMAT_ERRORS], "format_errors"));
    assert(!strcmp(diag_names[1][ATB_D1_BLE_LAST_DISCONNECT_REASON], "ble_last_disconnect_reason"));
    assert(!strcmp(diag_names[3][ATB_D3_WORKER_MAX_QUEUE_MS], "worker_max_queue_ms"));
    return 0;
}
C
"${CC:-cc}" -std=c11 -Wall -Wextra -Werror -pedantic \
  -I"$app/src" -I"$lib/src" -I"$lib/include" -I"$tmp" -I"$app/tests/fakes" -I"$lib/src/wire" -I"$tmp" "$tmp/schema.c" -o "$tmp/schema"
"$tmp/schema"
echo 'PASS: diagnostic display schema generated from local library schema'
"${CC:-cc}" -std=c99 -Wall -Wextra -Werror -pedantic -g \
  -fsanitize=address,undefined -fno-omit-frame-pointer \
  -I"$app/src" "$app/src/atb_tput_model.c" "$app/tests/test_throughput.c" -o "$tmp/throughput"
ASAN_OPTIONS=detect_leaks=0 "$tmp/throughput"
"${CC:-cc}" -std=c99 -Wall -Wextra -Werror -pedantic -g \
  -fsanitize=address,undefined -fno-omit-frame-pointer \
  -I"$app/src" "$app/src/atb_b6_model.c" "$app/tests/test_b6_model.c" -o "$tmp/b6_model"
ASAN_OPTIONS=detect_leaks=0 "$tmp/b6_model"
echo 'PASS: B6 ADC BLE framing, sample encoding, and CRC rejection'
"${CC:-cc}" -std=c99 -Wall -Wextra -Werror -pedantic -g \
  -fsanitize=address,undefined -fno-omit-frame-pointer \
  -I"$app/src" "$app/src/atb_tput_model.c" "$app/src/atb_val007_model.c" \
  "$app/tests/test_val007_model.c" -o "$tmp/val007_model"
ASAN_OPTIONS=detect_leaks=0 "$tmp/val007_model"
echo 'PASS: VAL-007 BLE Write validation, sequence, duplicate, reorder and corruption checks'
if command -v node >/dev/null 2>&1; then
  node --check "$app/tools/throughput_peer.js"
  node "$app/tests/test_throughput_peer.js"
  node "$app/tests/test_throughput_browser.js"
else
  echo 'SKIP: JavaScript peer tests require Node.js (not a firmware/build dependency)'
fi
bash "$lib/tests/run_host_tests.sh"
python3 -B "$app/tests/check_library_migration.py"

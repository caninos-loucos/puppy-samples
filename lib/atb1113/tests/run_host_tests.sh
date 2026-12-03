#!/bin/sh
set -eu
lib=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT HUP INT TERM
python3 -B "$lib/generate_diag.py" "$lib/src/wire/puppy_diag.h" "$tmp/atb_diag_fields.h"
set --
if [ -n "${ATB_ADC_SERVICE_DIR:-}" ]; then
 set -- -DATB_ADC_SERVICE_INTEGRATION "-I$ATB_ADC_SERVICE_DIR/src/include" "$ATB_ADC_SERVICE_DIR/src/main/adc_service.c"
fi
"${CC:-cc}" "$@" -D_GNU_SOURCE -std=gnu11 -Wall -Wextra -Werror -g \
 -DCONFIG_ATB1113_RX_PRIORITY=4 -DCONFIG_MAIN_THREAD_PRIORITY=10 \
 -DCONFIG_ATB1113_CALLBACK_PRIORITY=6 -DCONFIG_ATB1113_EVENT_DEPTH=16 \
 -DCONFIG_ATB1113_TRANSACTION_MS=200 -DCONFIG_ATB1113_TEST_HOOKS=1 \
 -fsanitize=address,undefined -fno-omit-frame-pointer -pthread \
 -I"$lib/tests/fakes" -I"$lib/src" -I"$lib/include" -I"$lib/src/wire" -I"$tmp" \
 "$lib/src/atb_client.c" "$lib/src/atb_adc.c" "$lib/src/atb_api.c" "$lib/src/atb_ble_name.c" "$lib/src/atb_central.c" "$lib/src/atb_pm.c" "$lib/src/atb_ble_model.c" "$lib/src/atb_mode.c" \
 "$lib/src/atb_protocol.c" "$lib/src/wire/puppy_protocol.c" \
 "$lib/tests/host_kernel.c" "$lib/tests/test_api.c" -o "$tmp/api"
ASAN_OPTIONS=detect_leaks=0 "$tmp/api"
"${CC:-cc}" -D_GNU_SOURCE -std=gnu11 -Wall -Wextra -Werror -g \
 -fsanitize=address,undefined -fno-omit-frame-pointer -pthread \
 -I"$lib/tests/fakes" -I"$lib/src" -I"$lib/include" -I"$lib/src/wire" -I"$tmp" \
 "$lib/src/atb_ble_model.c" "$lib/tests/test_model.c" -o "$tmp/model"
ASAN_OPTIONS=detect_leaks=0 "$tmp/model"
"${CC:-cc}" -D_GNU_SOURCE -std=gnu11 -Wall -Wextra -Werror -g \
 -fsanitize=address,undefined -fno-omit-frame-pointer -pthread \
 -I"$lib/tests/fakes" -I"$lib/src" -I"$lib/include" -I"$lib/src/wire" -I"$tmp" \
 "$lib/src/atb_adc.c" "$lib/tests/test_adc_model.c" -o "$tmp/adc_model"
ASAN_OPTIONS=detect_leaks=0 "$tmp/adc_model"

"${CC:-cc}" -D_GNU_SOURCE -std=gnu11 -Wall -Wextra -Werror -g \
 -fsanitize=address,undefined -fno-omit-frame-pointer -pthread \
 -I"$lib/tests/fakes" -I"$lib/src" -I"$lib/include" -I"$lib/src/wire" -I"$tmp" \
 "$lib/src/atb_adc.c" "$lib/tests/test_adc_validation.c" -o "$tmp/adc_validation"
ASAN_OPTIONS=detect_leaks=0 "$tmp/adc_validation"
python3 -B "$lib/tests/test_wire_check.py"

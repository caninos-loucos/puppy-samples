"""Optional maintenance check; firmware checkout is never a build dependency."""
import argparse
from pathlib import Path
import re

from adc_wire_compat import check_adc_formats, check_adc_headers

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument('--firmware', type=Path, required=True)
args = parser.parse_args()
wire = Path(__file__).resolve().parents[1] / 'src/wire'
for filename, marker in [
    ('puppy_protocol.h', None),
    ('puppy_pm.h', 'struct puppy_pm_observation'),
    ('ble_service.h', '/* No platform operation'),
    ('command_dispatcher.h', 'bool puppy_dispatch'),
]:
    expected = (args.firmware / 'src/include' / filename).read_text()
    if marker is not None:
        expected = expected.split(marker)[0].replace('#include "uart_transport.h"\n', '').rstrip()
        if expected.endswith('#endif'):
            expected = expected[:-len('#endif')].rstrip()
        expected += '\n#endif\n'
    assert (wire / filename).read_text() == expected, f'Wire schema drift: {filename}'
assert (wire / 'puppy_protocol.c').read_bytes() == (args.firmware / 'src/main/puppy_protocol.c').read_bytes(), 'Codec drift'
print('PASS: local Puppy wire schema and unchanged codec match the specified ATB firmware')

# Page 4 was appended after firmware-only declarations. Compare every wire enum
# and its relevant constants, not the header guard or declaration position.
firmware_diag = (args.firmware / 'src/include/puppy_diag.h').read_text()
local_diag = (wire / 'puppy_diag.h').read_text()
for page in range(5):
    pattern = r'enum puppy_diag_page' + str(page) + r'\s*\{(.*?)\};'
    def fields(text):
        match = re.search(pattern, text, re.S)
        assert match, f'Missing diagnostic page {page}'
        return re.sub(r'\s+', '', match.group(1))
    assert fields(local_diag) == fields(firmware_diag), f'Diagnostic page {page} drift'
for name in ('PUPPY_GET_DIAG', 'PUPPY_DIAG_VERSION', 'PUPPY_DIAG_MAX_FIELDS'):
    def value(text):
        return re.search(r'^#define ' + name + r'\s+(.+)$', text, re.M).group(1).strip()
    assert value(local_diag) == value(firmware_diag), f'Diagnostic constant {name} drift'
check_adc_headers(args.firmware / 'src/include/adc_wire.h', wire.parent.parent / 'include/atb_adc_types.h')
check_adc_formats(
    wire.parent / 'atb_adc.c',
    args.firmware / 'src/main/adc_service.c',
)
print('PASS: diagnostic pages 0..4 and semantic ADC UART API v1 match the specified firmware')

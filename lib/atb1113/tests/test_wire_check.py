"""Exercise the optional compatibility checker without a firmware checkout."""
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tempfile
from adc_wire_compat import check_adc_formats
lib = Path(__file__).resolve().parents[1]
with tempfile.TemporaryDirectory(prefix='atb-wire-audit-') as tmp:
    root = Path(tmp)
    inc = root / 'src/include'
    main = root / 'src/main'
    inc.mkdir(parents=True)
    main.mkdir()
    for p in (lib / 'src/wire').glob('*.h'):
        shutil.copy2(p, inc / p.name)
    public_adc = (lib / 'include/atb_adc_types.h').read_text()
    for name in ('atb_adc_stream_start', 'atb_adc_stream_block', 'atb_adc_stream_stats'):
        public_adc, count = re.subn(
            rf'\nstruct {name}\s*\{{.*?\}};\n', '\n', public_adc, count=1, flags=re.S)
        assert count == 1, name
    (inc / 'adc_wire.h').write_text(public_adc)
    shutil.copy2(lib / 'src/wire/puppy_protocol.c', main / 'puppy_protocol.c')
    command = [sys.executable, '-B', str(lib/'tests/check_wire_compatibility.py'), '--firmware', str(root)]
    subprocess.run(command, check=True, stdout=subprocess.DEVNULL)

    # Firmware implementation details are deliberately outside the public
    # header contract and must not cause compatibility failures.
    adc_wire = inc / 'adc_wire.h'
    original_wire = adc_wire.read_text()
    adc_wire.write_text(original_wire.replace(
        '#endif\n', '#define ADC_STREAM_QUEUE_DEPTH 9u\n#endif\n'))
    subprocess.run(command, check=True, stdout=subprocess.DEVNULL)
    adc_wire.write_text(original_wire)

    for name, old, new in [('command_dispatcher.h', '1u << 12', '1u << 13'),
                           ('puppy_diag.h', 'D4_ADC_STARTS', 'D4_ADC_STARTS_CHANGED'),
                           ('adc_wire.h', '0x30u', '0x3au')]:
        p = inc/name
        original = p.read_text()
        assert old in original
        p.write_text(original.replace(old,new))
        result = subprocess.run(command, capture_output=True)
        assert result.returncode, name
        p.write_text(original)

    # The format checker must reject an offset change even when all numeric
    # command IDs and limits remain unchanged.
    adc_source = (lib / 'src/atb_adc.c').read_text()
    assert 'b->raw[0]=adc_u16(p+15)' in adc_source
    bad_source = root / 'bad_atb_adc.c'
    bad_source.write_text(adc_source.replace(
        'b->raw[0]=adc_u16(p+15)', 'b->raw[0]=adc_u16(p+16)', 1))
    try:
        check_adc_formats(bad_source)
    except AssertionError:
        pass
    else:
        raise AssertionError('STREAM DATA offset drift was not detected')
print('PASS: compatibility checker detects capability, diagnostic, ADC definition and format drift')

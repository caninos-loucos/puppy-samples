"""Semantic ADC UART compatibility checks shared by firmware and Puppy tests."""

from pathlib import Path
import re


# Only values that are part of the public UART contract belong here. Firmware
# queue depths, defaults and diagnostic-only extensions deliberately do not.
EXPECTED_SHARED = {
    "ADC_API_VERSION": 1,
    "ADC_GET_CAPS": 0x30,
    "ADC_GET_CONFIG": 0x31,
    "ADC_GET_STATUS": 0x32,
    "ADC_CONFIG": 0x33,
    "ADC_START": 0x34,
    "ADC_STOP": 0x35,
    "ADC_READ": 0x36,
    "ADC_SCAN": 0x37,
    "ADC_CANCEL": 0x38,
    "ADC_ACK": 0x39,
    "ADC_STREAM_START": 0x3A,
    "ADC_STREAM_STOP": 0x3B,
    "ADC_STREAM_STATS": 0x3C,
    "ADC_EVENT_DATA": 0xE4,
    "ADC_EVENT_DONE": 0xE5,
    "ADC_EVENT_STREAM_DATA": 0xE6,
    "ADC_MASK": 0x3F,
    "ADC_BLOCK_MAX": 16,
    "ADC_STREAM_BLOCK_SAMPLES": 80,
    "ADC_STREAM_STATS_SIZE": 120,
    "ADC_STREAM_PERIOD_MIN_US": 500,
    "ADC_STREAM_PERIOD_MAX_US": 60000,
    "ADC_CONFIG_SIZE": 18,
    "ADC_STATUS_SIZE": 24,
    "ADC_CAPS_SIZE": 24,
    "ADC_MAX_SCANS": 10000,
    "ADC_MAX_SAMPLES": 60000,
    "ADC_MAX_JOB_MS": 120000,
    "ADC_STREAM_MS": 5000,
    "ADC_MIN_TIMEOUT_MS": 10,
    "ADC_MAX_TIMEOUT_MS": 200,
    "ADC_MAX_SETTLE_MS": 20,
}

FIRMWARE_PRIVATE = {
    "ADC_STREAM_DIAG",
    "ADC_STREAM_DIAG_SIZE",
    "ADC_STREAM_PERIOD_DEFAULT_US",
    "ADC_STREAM_PERIOD_US",
    "ADC_STREAM_WARMUP_COUNT",
    "ADC_STREAM_HEADER_SIZE",
    "ADC_STREAM_MAX_PAYLOAD",
    "ADC_STREAM_QUEUE_DEPTH",
}

LEGACY_ENUMS = ("atb_adc_state", "atb_adc_error", "atb_adc_outcome")
LEGACY_STRUCTS = (
    "atb_adc_config",
    "atb_adc_caps",
    "atb_adc_status",
    "atb_adc_sample",
    "atb_adc_block",
    "atb_adc_done",
)
PUBLIC_STREAM_STRUCTS = (
    "atb_adc_stream_start",
    "atb_adc_stream_block",
    "atb_adc_stream_stats",
)


def _defines(text):
    result = {}
    for name, value in re.findall(r"^#define\s+(ADC_[A-Z0-9_]+)\s+(.+)$", text, re.M):
        value = value.split("/*", 1)[0].strip()
        if re.fullmatch(r"(?:0[xX][0-9a-fA-F]+|[0-9]+)[uUlL]*", value):
            result[name] = int(re.sub(r"[uUlL]+$", "", value), 0)
    return result


def _body(text, kind, name):
    match = re.search(rf"\b{kind}\s+{name}\s*\{{(.*?)\}};", text, re.S)
    assert match, f"missing {kind} {name}"
    return re.sub(r"\s+", "", match.group(1))


def check_adc_headers(firmware_header, public_header):
    firmware_text = Path(firmware_header).read_text()
    public_text = Path(public_header).read_text()
    firmware = _defines(firmware_text)
    public = _defines(public_text)

    for name, expected in EXPECTED_SHARED.items():
        assert firmware.get(name) == expected, (
            f"firmware ADC definition {name}: expected {expected:#x}, "
            f"found {firmware.get(name)!r}"
        )
        assert public.get(name) == expected, (
            f"public ADC definition {name}: expected {expected:#x}, "
            f"found {public.get(name)!r}"
        )

    for name in FIRMWARE_PRIVATE:
        assert name not in public_text, f"firmware-private ADC definition leaked into public header: {name}"

    for name in LEGACY_ENUMS:
        assert _body(firmware_text, "enum", name) == _body(public_text, "enum", name), (
            f"shared ADC enum drift: {name}"
        )
    for name in LEGACY_STRUCTS:
        assert _body(firmware_text, "struct", name) == _body(public_text, "struct", name), (
            f"shared ADC model drift: {name}"
        )
    for name in PUBLIC_STREAM_STRUCTS:
        _body(public_text, "struct", name)
        assert not re.search(rf"\bstruct\s+{name}\s*\{{", firmware_text), (
            f"public Puppy model must not be part of firmware wire header: {name}"
        )


def _compact(text):
    text = re.sub(r"/\*.*?\*/", "", text, flags=re.S)
    text = re.sub(r"//.*", "", text)
    return re.sub(r"\s+", "", text)


def _require(compact, fragment, description):
    assert _compact(fragment) in compact, f"ADC wire format drift: {description}"


def _p16(value):
    return bytes((value & 0xFF, (value >> 8) & 0xFF))


def _p32(value):
    return _p16(value) + _p16(value >> 16)


def _u16(data, offset):
    return data[offset] | data[offset + 1] << 8


def _u32(data, offset):
    return _u16(data, offset) | _u16(data, offset + 2) << 16


def check_adc_formats(library_source, firmware_source=None):
    """Check implemented offsets plus independent little-endian golden vectors."""
    library = _compact(Path(library_source).read_text())
    for fragment, description in (
        ("uint8_t physical=channel_to_lradc(channel);uint8_t p[5]={physical,0,0,avg,transmit?1u:0u};adc_p16(p+1,period_us);", "START request fields and public-to-physical channel mapping"),
        ("request(ADC_STREAM_START,p,sizeof(p),out)", "START command and size"),
        ("out->length!=13", "START response size"),
        ("channel_to_poodle(out->data[8]),out->data[9],out->data[10],out->data[11],out->data[12]", "START response channel translation and offsets"),
        ("request(ADC_STREAM_STOP,NULL,0,out)", "STOP empty request"),
        ("request(ADC_STREAM_STATS,NULL,0,out)", "STATS empty request"),
        ("r->length!=2+ADC_STREAM_STATS_SIZE", "STATS response size"),
        ("s->id=adc_u32(p+4);s->period_us=adc_u32(p+8);", "STATS identity offsets"),
        ("s->conversion_total_cycles=read64(p+60)", "STATS conversion sum offset"),
        ("s->jitter_min_cycles=adc_u32(p+68)", "STATS jitter offset"),
        ("s->interval_min_cycles=adc_u32(p+84)", "STATS interval offset"),
        ("s->raw_min=adc_u32(p+100)", "STATS raw offset"),
        ("s->discarded_on_stop=adc_u32(p+116)", "STATS final offset"),
        ("f->length!=17u+3u*(f->payload[13]-1u)", "STREAM DATA variable length"),
        ("id=adc_u32(p+1),seq=adc_u32(p+5),slot=adc_u32(p+9);uint8_t count=p[13]", "STREAM DATA metadata offsets"),
        ("b->raw[0]=adc_u16(p+15)", "STREAM DATA first sample offset"),
        ("unsigned o=17+3*(i-1)", "STREAM DATA delta entries"),
    ):
        _require(library, fragment, description)

    if firmware_source is not None and Path(firmware_source).is_file():
        firmware = _compact(Path(firmware_source).read_text())
        for fragment, description in (
            ("(q->length!=3&&q->length!=5)", "firmware START accepted sizes"),
            ("adc_u16(q->payload+1)", "firmware START period offset"),
            ("q->payload[3]>1||q->payload[4]>1", "firmware START extended fields"),
            ("adc_p32(a.response.payload+3,a.stream_id);adc_p16(a.response.payload+7,a.stream_period_us);", "firmware START response identity offsets"),
            ("a.response.payload[9]=channel;a.response.payload[10]=ADC_STREAM_BLOCK_SAMPLES;", "firmware START response channel/block offsets"),
            ("a.response.payload[11]=ADC_STREAM_WARMUP_COUNT", "firmware START response warmup offset"),
            ("if(q->type==ADC_STREAM_STATS){if(q->length)", "firmware STATS empty request"),
            ("if(q->type==ADC_STREAM_STOP){if(q->length)", "firmware STOP empty request"),
            ("uint8_t *p=r->payload+3;memset(p,0,ADC_STREAM_STATS_SIZE)", "firmware STATS body offset and size"),
            ("adc_p32(p+4,a.stream_id);adc_p32(p+8,a.stream_period_us);", "firmware STATS identity offsets"),
            ("adc_p32(p+o+8,a.stream_stats.discarded_on_stop)", "firmware STATS final offset"),
            ("p[0]=1;adc_p32(p+1,a.stream_id);adc_p32(p+5,a.stream_queue[slot].sequence);adc_p32(p+9,a.stream_queue[slot].first);", "firmware STREAM DATA metadata offsets"),
            ("p[13]=a.stream_queue[slot].count;p[14]=1", "firmware STREAM DATA count/encoding offsets"),
            ("adc_p16(p+15,a.stream_queue[slot].raw[0])", "firmware STREAM DATA first sample offset"),
            ("p[o++]=a.stream_queue[slot].delta[i];adc_p16(p+o,a.stream_queue[slot].raw[i]);o+=2;", "firmware STREAM DATA delta entries"),
        ):
            _require(firmware, fragment, description)

    # START request: channel=2, period=2000 us, AVG encoding=1, TX enabled.
    start = bytes((2,)) + _p16(2000) + bytes((1, 1))
    assert start == bytes.fromhex("02 d0 07 01 01")
    assert _u16(start, 1) == 2000 and len(start) == 5

    # Public START response after the transport status byte has been removed.
    start_reply = bytes((1, 0)) + _p32(0x11223344) + _p16(2000) + bytes((2, 80, 10, 1, 1))
    assert len(start_reply) == 13
    assert _u32(start_reply, 2) == 0x11223344 and _u16(start_reply, 6) == 2000
    assert start_reply[8:] == bytes((2, 80, 10, 1, 1))

    # STOP and STATS requests are empty. Their successful result contains the
    # API version/error prefix followed by the fixed 120-byte statistics body.
    assert len(b"") == 0
    stats = bytearray(120)
    stats[0:3] = bytes((1, 1, 2))
    stats[4:8] = _p32(0x11223344)
    stats[8:12] = _p32(2000)
    for index in range(12):
        stats[12 + 4 * index:16 + 4 * index] = _p32(index + 1)
    stats[60:68] = _p32(0x55667788) + _p32(0x11223344)
    stats[116:120] = _p32(9)
    assert len(stats) == EXPECTED_SHARED["ADC_STREAM_STATS_SIZE"]
    assert _u32(stats, 4) == 0x11223344 and _u32(stats, 8) == 2000
    assert _u32(stats, 12) == 1 and _u32(stats, 56) == 12
    assert _u32(stats, 60) == 0x55667788 and _u32(stats, 64) == 0x11223344
    assert _u32(stats, 116) == 9 and len(bytes((1, 0)) + stats) == 122

    # STREAM DATA with three real samples. Deltas affect timestamps only; no
    # intermediate samples are inserted by the wire representation.
    stream = bytearray((1,))
    stream += _p32(0x11223344) + _p32(7) + _p32(100)
    stream += bytes((3, 1)) + _p16(0x1234)
    stream += bytes((2,)) + _p16(0x5678)
    stream += bytes((3,)) + _p16(0x9ABC)
    assert len(stream) == 17 + 3 * (3 - 1)
    assert _u32(stream, 1) == 0x11223344 and _u32(stream, 5) == 7
    assert _u32(stream, 9) == 100 and stream[13:15] == bytes((3, 1))
    assert (_u16(stream, 15), stream[17], _u16(stream, 18), stream[20], _u16(stream, 21)) == (
        0x1234, 2, 0x5678, 3, 0x9ABC
    )
    assert 17 + 3 * (EXPECTED_SHARED["ADC_STREAM_BLOCK_SAMPLES"] - 1) == 254


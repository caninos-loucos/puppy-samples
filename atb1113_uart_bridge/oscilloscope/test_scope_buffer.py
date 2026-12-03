import math
from pathlib import Path
import sys
import unittest

from scope_buffer import SampleBuffer

TOOLS_DIR = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(TOOLS_DIR))
import adc_stream_test as stream_client


class SampleBufferTests(unittest.TestCase):
    def test_continuous_mode_keeps_small_slot_gap_and_time_axis(self):
        data = SampleBuffer(period_us=2000, max_points=20)
        self.assertTrue(data.append(0, 10))
        self.assertTrue(data.append(1, 20))
        self.assertTrue(data.append(4, 40))
        xs, ys = data.snapshot()
        self.assertEqual(xs, [0.0, 0.002, 0.008])
        self.assertEqual(ys, [10, 20, 40])

    def test_gap_mode_separates_every_skipped_slot(self):
        data = SampleBuffer(period_us=2000, continuous=False)
        data.append(0, 10)
        data.append(1, 20)
        data.append(4, 40)
        xs, ys = data.snapshot()
        self.assertEqual(xs, [0.0, 0.002, 0.008, 0.008])
        self.assertEqual(ys[:2], [10, 20])
        self.assertTrue(math.isnan(ys[2]))
        self.assertEqual(ys[3], 40)

    def test_synthetic_5hz_square_wave_preserves_slots_and_large_gap_break(self):
        data = SampleBuffer(period_us=2000, max_points=2000, break_gap_us=20000)
        omitted = {20, 210, 211, 212, 400, 401, 402, 403, 404, 405,
                   406, 407, 408, 409, 410, 411, 412}
        real = []
        for slot in range(1000):  # 500 S/s, 2 seconds of a 5 Hz square wave
            if slot in omitted:
                continue
            raw = 60000 if slot % 100 < 50 else 1000
            real.append((slot, raw))
            data.append(slot, raw)

        xs, ys = data.snapshot()
        self.assertEqual(sum(not math.isnan(value) for value in ys), len(real))
        self.assertEqual(xs[real.index((21, 60000))], 21 * 0.002)
        self.assertEqual(ys[real.index((21, 60000))], 60000)
        self.assertTrue(any(math.isnan(value) for value in ys))  # 28 ms gap > 20 ms
        # The short 4 ms discontinuity is connected in continuous mode.
        between_short_gap = [y for x, y in zip(xs, ys) if 0.038 <= x <= 0.044]
        self.assertTrue(all(not math.isnan(value) for value in between_short_gap))

    def test_gap_policy_can_be_changed_without_losing_samples(self):
        data = SampleBuffer(period_us=2000, break_gap_us=20000)
        data.append(0, 5)
        data.append(2, 6)
        continuous = data.snapshot()
        data.set_gap_policy(continuous=False)
        separated = data.snapshot()
        self.assertEqual(sum(not math.isnan(v) for v in continuous[1]), 2)
        self.assertEqual(sum(not math.isnan(v) for v in separated[1]), 2)
        self.assertTrue(math.isnan(separated[1][1]))

    def test_rejects_duplicate_or_old_slots(self):
        data = SampleBuffer()
        self.assertTrue(data.append(10, 1))
        self.assertFalse(data.append(10, 2))
        self.assertFalse(data.append(9, 3))
        self.assertEqual(data.snapshot()[1], [1])

    def test_buffer_is_bounded(self):
        data = SampleBuffer(period_us=1000, max_points=4)
        for slot in range(10):
            data.append(slot, slot)
        xs, ys = data.snapshot()
        self.assertLessEqual(len(xs), 4)
        self.assertEqual(ys[-1], 9)

    def test_clear_can_change_period(self):
        data = SampleBuffer()
        data.append(1, 5)
        data.clear(period_us=500)
        data.append(2, 6)
        self.assertEqual(data.snapshot(), ([0.001], [6]))

    def test_existing_stream_parser_emits_validated_slot_raw_samples(self):
        buffer = SampleBuffer(period_us=2000)
        stats = stream_client.StreamStats(7, buffer.append)
        payload = bytearray(stream_client.BLOCK_HEADER.pack(1, 7, 0, 0, 3, 1))
        payload += (1000).to_bytes(2, "little")
        payload += bytes((1,)) + (1100).to_bytes(2, "little")
        payload += bytes((3,)) + (1300).to_bytes(2, "little")
        stats.accept(bytes(payload))
        xs, ys = buffer.snapshot()
        self.assertEqual(xs, [0.0, 0.002, 0.008])
        self.assertEqual(ys[:2], [1000, 1100])
        self.assertEqual(ys[2], 1300)
        self.assertEqual((stats.samples, stats.missing), (3, 2))


if __name__ == "__main__":
    unittest.main()

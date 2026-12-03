import sys
from pathlib import Path
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from poodle_adc_channels import lradc_for_input


class PoodleADCChannelMapTest(unittest.TestCase):
    def test_all_poodle_inputs_map_to_the_board_lradc_pins(self):
        self.assertEqual([lradc_for_input(ch) for ch in range(6)], [2, 1, 0, 4, 5, 3])

    def test_invalid_input_indices_are_rejected(self):
        for channel in (-1, 6, "0"):
            with self.subTest(channel=channel), self.assertRaises(ValueError):
                lradc_for_input(channel)


if __name__ == "__main__":
    unittest.main()

"""Bounded time-axis buffer for ADC slot-indexed samples."""
from collections import deque
import math


class SampleBuffer:
    def __init__(self, period_us=2000, max_points=30000,
                 continuous=True, break_gap_us=20000):
        if period_us <= 0 or max_points < 2:
            raise ValueError("period_us and max_points must be positive")
        if break_gap_us <= 0:
            raise ValueError("break_gap_us must be positive")
        self.period_us = period_us
        self.continuous = bool(continuous)
        self.break_gap_us = int(break_gap_us)
        # Store only real samples. Rendering separators are generated in
        # snapshot() from the selected policy and never become ADC data.
        self._points = deque(maxlen=max_points)
        self._last_slot = None

    def set_gap_policy(self, continuous=True, break_gap_us=20000):
        if break_gap_us <= 0:
            raise ValueError("break_gap_us must be positive")
        self.continuous = bool(continuous)
        self.break_gap_us = int(break_gap_us)

    def clear(self, period_us=None):
        if period_us is not None:
            if period_us <= 0:
                raise ValueError("period_us must be positive")
            self.period_us = period_us
        self._points.clear()
        self._last_slot = None

    def append(self, slot, raw):
        slot = int(slot) & 0xFFFFFFFF
        raw = int(raw)
        if not 0 <= raw <= 0xFFFF:
            raise ValueError("raw ADC value must fit in 16 bits")
        if self._last_slot is not None:
            delta = (slot - self._last_slot) & 0xFFFFFFFF
            if delta == 0 or delta >= 0x80000000:
                return False
        self._points.append((slot, raw))
        self._last_slot = slot
        return True

    def snapshot(self, window_s=None):
        if not self._points:
            return [], []
        points = list(self._points)
        if window_s is not None:
            right = self._last_slot * self.period_us / 1_000_000.0
            left = right - window_s
            points = [point for point in points
                      if point[0] * self.period_us / 1_000_000.0 >= left]
        xs, ys = [], []
        previous_slot = None
        for slot, raw in points:
            if previous_slot is not None:
                delta = (slot - previous_slot) & 0xFFFFFFFF
                gap_has_missing_slots = delta > 1
                break_line = gap_has_missing_slots and (
                    not self.continuous or delta * self.period_us > self.break_gap_us
                )
                if break_line:
                    x = slot * self.period_us / 1_000_000.0
                    xs.append(x)
                    ys.append(math.nan)
            xs.append(slot * self.period_us / 1_000_000.0)
            ys.append(raw)
            previous_slot = slot
        return xs, ys

    @property
    def latest_time_s(self):
        if self._last_slot is None:
            return 0.0
        return self._last_slot * self.period_us / 1_000_000.0

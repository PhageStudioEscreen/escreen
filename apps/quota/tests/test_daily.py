"""Offline checks for schedules, rollover, recent usage and recovery."""
from datetime import datetime
from pathlib import Path
import sys
import tempfile
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "resources"))
import codex_limits as api


def stamp(day, hour=9, minute=0):
    return int(datetime(2027, 1, day, hour, minute, tzinfo=api.WORK_ZONE).timestamp())


class DailyTest(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.history = Path(tmp.name) / "history.json"
        self.config = self.history.with_name("config.json")

    def observe(self, now, left, reset=None, minutes=10080):
        return api.monitor({"windows": [{"left": left, "minutes": minutes,
                                          "reset": stamp(11) if reset is None else reset}]},
                           self.history, now)

    def test_spread_savings_without_redividing_during_day(self):
        self.assertEqual(self.observe(stamp(4), 100)["windows"][0]["budget"], [2000, 0])
        self.observe(stamp(4, 23, 58), 92)
        # 92 remaining for four workdays, not the original 20 per day.
        self.assertEqual(self.observe(stamp(5, 0, 3), 91)["windows"][0]["budget"], [2300, 100])
        self.assertEqual(self.observe(stamp(5, 14), 82)["windows"][0]["budget"], [2300, 1000])
        self.assertEqual(self.observe(stamp(6, 9), 81)["windows"][0]["budget"], [2700, 0])

    def test_first_observation_midweek_and_cumulative_guard(self):
        self.assertEqual(self.observe(stamp(5), 65)["windows"][0]["budget"], [1625, 0])
        result = self.observe(stamp(5, 17), 53)
        row = result["windows"][0]
        self.assertEqual(row["budget"], [1625, 1200])
        self.assertEqual(row["reserve"], 60)
        self.assertEqual(row["level"], 2)
        self.assertEqual(result["alert"], 1)

    def test_single_rest_day_and_custom_shift(self):
        api.save(self.config, {"days": 63, "workStart": 600, "workEnd": 900})
        result = self.observe(stamp(4, 12, 30), 100, stamp(11, 12, 30))
        self.assertEqual(result["windows"][0]["budget"], [833, 0])  # half Monday / six days
        row = self.observe(stamp(9), 30, stamp(11, 12, 30))["windows"][0]
        self.assertEqual(row["budget"], [2000, 0])  # Saturday plus half Monday
        self.assertEqual(self.observe(stamp(10), 30)["windows"][0]["budget"], [0, 0])

    def test_alternating_saturdays_use_same_anchor_after_year_boundary(self):
        for mode in (1, 2):
            plan = (31, mode, 540, 1080)
            days = [api.work_shares(stamp(i), stamp(i+2), plan)[1] for i in (2, 9, 16)]
            self.assertEqual(days[0], days[2])
            self.assertEqual(sum(days[:2]), 540)
        self.assertEqual(api.work_shares(stamp(4), stamp(11), (16, 0, 540, 1080)), [0, 0, 540])

    def test_bad_and_legacy_configuration(self):
        for content in ({"sound": False}, {"days": 0}, {"saturday": 9}, {"workEnd": 400},
                        {"days": True}, {"workStart": 63}, {"days": 32, "saturday": 2}):
            api.save(self.config, content)
            self.assertEqual(api.schedule(self.config), api.DEFAULT_WORK)

    def test_speed_independent_of_chart_resolution(self):
        for minutes in (300, 10080):
            self.history.unlink(missing_ok=True)
            for i in range(13):
                row = self.observe(stamp(4) + i*300, 100-i, stamp(4)+minutes*60, minutes)["windows"][0]
                if i == 5:
                    self.assertEqual(row["speed"], [-1, -1])
                if i == 6:
                    self.assertEqual(row["speed"], [6, -1])
            self.assertEqual(row["speed"], [6, 12])
            self.assertEqual(self.observe(stamp(4)+4800, 85, stamp(4)+minutes*60, minutes)
                             ["windows"][0]["speed"], [-1, -1])

    def test_recovery_requires_confirmed_new_cycle(self):
        end = stamp(4, 14)
        self.assertNotIn("recovered", self.observe(end-60, 1, end, 300))
        self.assertNotIn("recovered", self.observe(end, 100, end, 300))
        api.monitor({}, self.history, end+100)
        self.assertIsNone(api.offline_summary(self.history, end+100))
        new = self.observe(end+300, 97, end+18000, 300)
        self.assertEqual(new["recovered"], 1)
        self.assertEqual(new["windows"][0]["speed"], [-1, -1])
        self.assertNotIn("recovered", self.observe(end+600, 100, end+18000, 300))

    def test_no_recovery_on_same_window_stale_or_unconfirmed(self):
        end = stamp(11)
        self.observe(end-1000, 0, end)
        self.assertNotIn("recovered", self.observe(end-700, 80, end+1))
        self.assertNotIn("recovered", self.observe(end+2, 50, end+604800))
        self.assertNotIn("recovered", self.observe(end+604800+86401, 100, end+1209600))

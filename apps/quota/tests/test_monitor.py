"""Clock-controlled, offline quota and history tests."""
from datetime import date, datetime
import json
from pathlib import Path
import sys
import tempfile
import unittest
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "resources"))
import codex_limits as api


class MonitorTest(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.path = Path(tmp.name) / "history.json"
        self.start = int(datetime(2026, 12, 31, 23, 50).timestamp())

    def sample(self, left, minutes=300, elapsed=0, reset=None):
        row = {"left": left, "minutes": minutes,
               "reset": self.start + minutes * 60 if reset is None else reset}
        return api.monitor({"windows": [row]}, self.path, self.start + elapsed)

    def test_thresholds_restart_and_reset(self):
        self.start = int(datetime(2027, 1, 4, 8, tzinfo=api.WORK_ZONE).timestamp())
        for minutes, low, critical in ((300, 20, 10), (10080, 75, 65)):
            self.path.unlink(missing_ok=True)  # Each policy has an independent test clock.
            for i, (left, level, ring) in enumerate([(low+1, 0, False), (low, 2, True), (low-1, 2, False),
                                                       (critical, 3, True), (low, 2, False), (critical, 3, False),
                                                       (0, 4, True), (0, 4, False)]):
                result = self.sample(left, minutes, i * 30, self.start + minutes*60 + i%3)
                self.assertEqual(result["windows"][0]["level"], level)
                self.assertEqual("alert" in result, ring)
            new = self.sample(critical, minutes, minutes * 60 + 1, self.start + 2 * minutes * 60)
            self.assertEqual(new["alert"], 1)
            self.assertEqual(len(new["windows"][0]["points"]), 1)

    def test_first_workday_budget_and_rearm(self):
        self.start = int(datetime(2027, 1, 4, 9, tzinfo=api.WORK_ZONE).timestamp())
        for hour, left, reserve, level, sound in [
            (1, 80, 80, 0, False), (2, 76, 80, 0, False), (3, 75, 80, 2, True),
            (4, 72, 80, 2, False), (5, 65, 80, 3, True), (6, 64, 80, 3, False),
            (24, 64, 60, 0, False), (26, 55, 60, 2, True), (27, 52, 60, 2, False),
            (48, 52, 40, 0, False), (72, 41, 20, 0, False), (96, 20, 0, 0, False),
            (100, 5, 0, 3, True), (101, 0, 0, 4, True)]:
            with self.subTest(hour=hour):
                result = self.sample(left, 10080, hour*3600)
                row = result["windows"][0]
                self.assertEqual((row["reserve"], row["level"], "alert" in result), (reserve, level, sound))

    def test_rolling_week_with_partial_days_and_weekend(self):
        def stamp(day, hour, minute=0):
            return int(datetime(2027, 1, day, hour, minute, tzinfo=api.WORK_ZONE).timestamp())

        reset = stamp(13, 13, 30)  # Wednesday: half a workday remains before reset.
        self.assertEqual([api.workday_reserve(stamp(day, 14), reset) for day in range(6, 13)],
                         [90, 70, 50, 50, 50, 30, 10])
        self.assertEqual(api.workday_reserve(stamp(13, 9), reset), 0)
        self.assertIsNone(api.workday_reserve(reset, reset))
        self.assertIsNone(api.workday_reserve(stamp(6, 14), 0))

    def test_weekend_and_midnight_do_not_repeat_same_overrun(self):
        self.start = int(datetime(2027, 1, 6, 9, tzinfo=api.WORK_ZONE).timestamp())
        self.assertIn("alert", self.sample(20, 10080, 3600))
        for day in (1, 2, 3, 4):
            self.assertNotIn("alert", self.sample(20, 10080, day * 86400))
        self.assertEqual(self.sample(18, 10080, 5 * 86400)["windows"][0]["level"], 0)

    def test_unknown_weekly_reset_falls_back_to_remaining(self):
        self.assertIn("alert", self.sample(30, 10080, reset=0))
        self.assertNotIn("alert", self.sample(29, 10080, 300, reset=0))
        self.assertIn("alert", self.sample(15, 10080, 600, reset=0))

    def test_quiet_tail_and_expired(self):
        for minutes, tail in ((300, 900), (10080, 21600)):
            self.assertNotIn("alert", self.sample(1, minutes, reset=self.start + tail))
            self.assertIn("alert", self.sample(0, minutes, reset=self.start + tail))
            self.assertNotIn("alert", self.sample(0, minutes, reset=self.start))

    def test_one_sound_for_two_windows(self):
        def both():
            return api.monitor({"windows": [{"left": 20, "minutes": 300, "reset": self.start+5000},
                                            {"left": 12, "minutes": 10080, "reset": self.start+604800}]},
                               self.path, self.start)
        self.assertEqual(both()["alert"], 2)
        self.assertNotIn("alert", both())

    def test_pace_requires_continuous_recent_drop(self):
        for minutes, step in ((300, 300), (10080, 7200)):
            self.path.unlink(missing_ok=True)
            for i, left in enumerate((99, 85, 68, 52)):
                result = self.sample(left, minutes, step*i)
                if i < 3:
                    self.assertEqual(result["windows"][0]["eta"], 0)
            self.assertGreater(result["windows"][0]["eta"], 0)
            self.assertEqual(result["windows"][0]["level"], 1 if minutes == 300 else 3)
            if minutes == 300:
                self.assertIn("alert", result)
            self.assertEqual(self.sample(51, minutes, step*7)["windows"][0]["eta"], 0)

    def test_year_boundary_days_and_missing(self):
        self.sample(100)
        self.sample(93, elapsed=300)
        row = self.sample(90, elapsed=600)["windows"][0]
        today, yesterday, week, last_week, month, last_month = row["periods"]
        self.assertEqual([today[0], yesterday[23], month[0], last_month[-1]], [3, 7, 3, 7])
        self.assertEqual(week[3:5], [7, 3])
        self.assertEqual(last_week, [-1]*7)
        self.assertEqual(self.sample(83, elapsed=4500)["windows"][0]["periods"][0][1], -1)

    def test_no_cross_reset_or_cross_bucket_totals(self):
        self.sample(90)
        self.sample(70, elapsed=300)
        self.sample(20, elapsed=500, reset=self.start+22000)
        row = self.sample(18, elapsed=550, reset=self.start+22000)["windows"][0]
        self.assertEqual(row["periods"][0][-1], 22)
        self.assertEqual(self.sample(90, 10080, 560)["windows"][0]["periods"][0], [-1]*24)

    def test_calendar_pruning_and_leap_year(self):
        ranges = api.periods(date(2024, 3, 1))
        self.assertEqual([len(r) for r in ranges], [1, 1, 7, 7, 31, 29])
        self.assertEqual(ranges[2][0], "2024-02-26")
        records = {k: [1] * 25 for k in ("2024-01-31", "2024-02-01", "2024-02-29", "2024-03-01")}
        kept = api.prune(records, ranges)
        self.assertNotIn("2024-01-31", kept)
        self.assertEqual(len(kept["2024-02-01"]), 1)
        self.assertEqual(len(kept["2024-02-29"]), 25)

    def test_weekly_bounded_and_wire_size(self):
        for i in range(7 * 12):
            result = self.sample(85, 10080, 7200 * i)
        row = result["windows"][0]
        self.assertLessEqual(len(row["points"]), api.MAX_POINTS)
        self.assertLess(len(json.dumps({"windows": [row, row]})), 8192)
        self.assertLess(self.path.stat().st_size, 65536)
        self.assertEqual(self.path.stat().st_mode & 0o777, 0o600)
        self.assertEqual(set(api.read_private(self.path)), {"10080", "latest"})  # gaps do not invent usage

    def test_no_repeat_alarm_if_history_write_fails(self):
        with patch.object(api, "save", side_effect=api.QueryError("storage")):
            result = self.sample(5)
            self.assertTrue(result["history_error"])
            self.assertNotIn("alert", result)
            self.assertEqual(result["windows"][0]["level"], 3)

    def test_offline_rollover_prunes_before_network(self):
        self.sample(90)
        self.sample(78, elapsed=300)
        session = self.path.with_name("session.json")
        api.save(session, {"access_token": "fixture", "refresh_token": "fixture"})
        future = datetime(2027, 2, 1, 1).timestamp()
        with patch.object(api.time, "time", return_value=future), patch.object(
                api, "usage", side_effect=api.QueryError("offline")), self.assertRaises(api.QueryError):
            api.run("query", session, None)
        self.assertEqual(api.read_private(self.path), {})

    def test_weekly_sampling_preserves_five_minute_deltas(self):
        now = int(datetime(2027, 1, 3, 12).timestamp())
        for i in range(10):
            result = api.monitor({"windows": [{"left": 90-i, "minutes": 10080,
                                                "reset": now+200000}]}, self.path, now+i*300)
        row = result["windows"][0]
        self.assertEqual(row["periods"][0][12], 9)
        self.assertEqual(row["periods"][2][6], 9)
        self.assertEqual(row["periods"][4][2], 9)
        self.assertEqual(len(row["points"]), 2)

    def test_logout_forgets_usage(self):
        self.sample(5)
        api.run("logout", self.path.with_name("session.json"), None)
        self.assertFalse(self.path.exists())

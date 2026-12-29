"""The headset logger samples the driver in its own process. The page reads only that sample."""
import ctypes
import json
import sys
import tempfile
import unittest
from pathlib import Path
from unittest import mock

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import card_memory as kernel
import gpu_meter
import ofxr
from launcher import app, card_memory


class Fake:
    def __init__(self):
        self.starts = self.ends = 0
        self.busy, self.error = 89, 0

    def nvmlInit_v2(self):
        self.starts += 1
        return 0

    def nvmlShutdown(self):
        self.ends += 1
        return 0

    def nvmlDeviceGetHandleByIndex_v2(self, index, pointer):
        if index != 0:
            return 1
        pointer._obj.value = 123
        return 0

    def nvmlDeviceGetMemoryInfo_v2(self, device, pointer):
        stats = pointer._obj
        if device.value != 123 or stats.version != 2 << 24 | ctypes.sizeof(stats):
            return 1
        stats.total = 16 << 30
        stats.used = 11212 << 20
        return 0

    def nvmlDeviceGetUtilizationRates(self, device, pointer):
        pointer._obj.gpu = self.busy
        return self.error

    def nvmlDeviceGetPowerUsage(self, device, pointer):
        pointer._obj.value = 223761
        return 0

    def nvmlDeviceGetClockInfo(self, device, kind, pointer):
        pointer._obj.value = 2790
        return kind


SAMPLE = {"busy_percent": 89, "used_mb": 11212, "total_mb": 16384, "watts": 223.8, "mhz": 2790}


class Readings(unittest.TestCase):
    def test_one_driver_handle_for_the_session(self):
        driver = Fake()
        meter = gpu_meter.Meter(lambda: driver)
        self.assertEqual(meter.read(), SAMPLE)
        driver.busy = 24
        self.assertEqual(meter.read(), SAMPLE | {"busy_percent": 24})
        self.assertEqual((driver.starts, driver.ends), (1, 0))
        meter.close()
        meter.close()
        self.assertEqual(driver.ends, 1)

    def test_a_failed_query_releases_the_library_and_reports_no_stale_reading(self):
        driver = Fake()
        meter = gpu_meter.Meter(lambda: driver)
        self.assertEqual(meter.read(), SAMPLE)
        driver.error = 9
        self.assertIsNone(meter.read())
        self.assertIsNone(meter.read())
        self.assertEqual((driver.starts, driver.ends), (1, 1))

    def test_optional_power_and_an_unavailable_driver(self):
        driver = Fake()
        driver.nvmlDeviceGetPowerUsage = lambda *args: 3
        meter = gpu_meter.Meter(lambda: driver)
        self.assertEqual(meter.read(), {k: v for k, v in SAMPLE.items() if k != "watts"})
        driver.busy = 145
        self.assertIsNone(meter.read())
        self.assertIsNone(gpu_meter.Meter(mock.Mock(side_effect=FileNotFoundError())).read())

    def test_runner_uses_direct_sample_before_cli(self):
        with mock.patch.object(gpu_meter.meter, "read", side_effect=[SAMPLE, None]), mock.patch.object(ofxr.subprocess, "run") as cli:
            cli.return_value.stdout = "2700, 16384, 72\n"
            self.assertEqual(ofxr.card(), SAMPLE)
            cli.assert_not_called()
            self.assertEqual(ofxr.card(), {"busy_percent": 72, "used_mb": 2700, "total_mb": 16384})
            cli.assert_called_once()

    def test_the_session_log_also_has_what_windows_says_of_the_game(self):
        said = {"pushed": 1200, "engines": {"0": 98.0}}
        with mock.patch.object(gpu_meter.meter, "read", return_value=SAMPLE), mock.patch.object(kernel, "of", return_value=said) as of:
            self.assertEqual(ofxr.card(pid=7), SAMPLE | {"outside": said})
            of.assert_called_once_with(7)


class Page(unittest.TestCase):
    def test_only_a_recent_valid_card_for_this_opening(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            run = "20260101-000001"
            path = root / "evidence" / "game" / run / "headset.jsonl"
            path.parent.mkdir(parents=True)
            self.assertIsNone(app.latest_card(root, run, 12))
            full = json.dumps({"at": 11, "card": SAMPLE, "ignored": "private"}) + "\n"
            path.write_text(full * 700 + '{"at":', encoding="utf-8")
            self.assertEqual(app.latest_card(root, run, 12), {k: v for k, v in SAMPLE.items() if k != "mhz"})  # the page has no place for it
            self.assertIsNone(app.latest_card(root, run, 10))
            self.assertIsNone(app.latest_card(root, run, 22))
            self.assertIsNone(app.latest_card(root, "../" + run, 12))
            for bad in (None, [], {}, SAMPLE | {"used_mb": -2}, SAMPLE | {"busy_percent": 180},
                        SAMPLE | {"used_mb": True}, SAMPLE | {"watts": "0 W"}, SAMPLE | {"watts": float("nan")}):
                path.write_text(full + json.dumps({"card": bad, "at": 11}) + "\n", encoding="utf-8")
                self.assertIsNone(app.latest_card(root, run, 12))
            path.write_text('{"at":bad}\n', encoding="utf-8")
            self.assertIsNone(app.latest_card(root, run, 12))


class LastSession(unittest.TestCase):
    def record(self, root, run, left, count=20):
        path = root / "evidence" / "game" / run / "headset.jsonl"
        path.parent.mkdir(parents=True)
        lines = [json.dumps({"at": 100 + 2 * i, "card": {"used_mb": 16376 - left, "total_mb": 16376, "busy_percent": 90}}) for i in range(count)]
        path.write_text("\n".join(lines) + '\n{"at":', encoding="utf-8")

    def test_tells_a_session_that_ran_out_of_card_memory(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            self.assertIsNone(card_memory.last_session(root))
            self.record(root, "20260101-000002", 1720)
            self.assertIsNone(card_memory.last_session(root), "memory to spare")
            self.record(root, "20260101-000003", 420)
            self.assertEqual(card_memory.last_session(root), {"seconds": 38, "least_mb": 420})
            self.record(root, "20260101-000004", 300, count=4)
            self.assertIsNone(card_memory.last_session(root), "only the newest session counts, and a moment is a loading")
            (root / "evidence" / "game" / "20260101-000005").mkdir()  # the simulator keeps no such record
            self.assertIsNone(card_memory.last_session(root))

import base64
import gzip
import json
from pathlib import Path, PureWindowsPath
import sys
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
import native_tick_capture as capture


def timing_frame(tick, samples):
    return {
        "tick": tick,
        "stats": [{"name": "server_tick_timings", "children": [{"name": "level_tick", "values": samples}]}],
    }


def capture_bytes(frames, encoding="utf8"):
    header = json.dumps({"encoding": encoding})
    lines = []
    for frame in frames:
        text = json.dumps(frame)
        if encoding == "base64-gzip":
            text = base64.b64encode(gzip.compress(text.encode())).decode("ascii")
        lines.append(text)
    return "\r\n".join([header, *lines]).encode("utf-8-sig")


class NativeTickCaptureTests(unittest.TestCase):
    def test_match_exact_bds_responses(self):
        started = "23:59:56.500 IFO [Server] Diagnostics capture started"
        saved_path = r"\\example.invalid\diagnostics dir\diagnostics_2026-11-28_00-00-08.mcstats"
        saved = f"00:00:08.250 IFO [Server] Diagnostics capture stopped - saved to '{saved_path}'"
        self.assertEqual(capture.STARTED.fullmatch(started + "\t ")["stamp"], "23:59:56.500")
        self.assertEqual(capture.SAVED.fullmatch(saved + "  ")["path"], saved_path)
        self.assertIsNotNone(capture.CAPTURE_FILE.fullmatch(PureWindowsPath(saved_path).name))
        self.assertIsNone(capture.STARTED.fullmatch(started + "\n"))
        self.assertIsNone(capture.SAVED.fullmatch(saved + " trailing text"))
        self.assertIsNone(capture.STARTED.fullmatch(started.replace("IFO [Server]", "IFO [Chat]")))
        self.assertIsNone(capture.CAPTURE_FILE.fullmatch("diagnostics_2026-11-28_00-00-08.mcstats.tmp"))

    def test_capture_duration_across_midnight_and_inclusive_limits(self):
        self.assertEqual(capture.capture_seconds("23:59:56.500", "00:00:08.250"), 11.75)
        self.assertEqual(capture.capture_seconds("13:28:14.100", "13:28:25.600"), 11.5)
        self.assertEqual(capture.capture_seconds("13:28:14.100", "13:28:28.100"), 14.0)
        for stop in ("13:28:25.599", "13:28:28.101", "13:28:27.00", "13:28:61.000", "12:28:27.000"):
            with self.subTest(stop=stop), self.assertRaises(ValueError):
                capture.capture_seconds("13:28:14.100", stop)

    def test_both_encodings_include_the_last_frame_and_use_nearest_rank(self):
        frames = [timing_frame(1, [1500] * 19), {"tick": 2, "stats": []}, timing_frame(3, [6500])]
        for encoding in ("utf8", "base64-gzip"):
            with self.subTest(encoding=encoding):
                self.assertEqual(capture.capture_summary(capture_bytes(frames, encoding)), {
                    "samples": 20, "medianMs": 1.5, "meanMs": 1.75, "p95Ms": 1.5, "maxMs": 6.5,
                })

    def test_reject_invalid_json_ticks_and_groups(self):
        timing = timing_frame(1, [42])["stats"][0]
        duplicate_children = timing | {"children": timing["children"] * 2}
        malformed = [
            capture_bytes([]),
            capture_bytes([{"tick": 1, "stats": []}]),
            capture_bytes([{"tick": 1, "stats": "server_tick_timings"}]),
            capture_bytes([{"tick": 1, "stats": [timing, timing]}]),
            capture_bytes([{"tick": 1, "stats": [duplicate_children]}]),
            capture_bytes([{"tick": 1, "stats": [timing | {"children": []}]}]),
            capture_bytes([timing_frame(True, [42])]),
            capture_bytes([timing_frame(2, [42]), timing_frame(2, [42])]),
            capture_bytes([timing_frame(2, [42]), timing_frame(1, [42])]),
            capture_bytes([timing_frame(1, [42])], "invalid"),
            b'{"encoding":"utf8","encoding":"base64-gzip"}',
            capture_bytes([timing_frame(1, [42])]).replace(b"\r\n", b"", 1),
            capture_bytes([timing_frame(1, [42])]) + b"\n\xff",
            capture_bytes([timing_frame(1, [42])], "base64-gzip") + b"\ninvalid!",
            capture_bytes([timing_frame(1, [42])], "base64-gzip") + b"\n" + base64.b64encode(b"badgzip"),
            capture_bytes([timing_frame(1, [42])], "base64-gzip")[:-4],
        ]
        for index, payload in enumerate(malformed):
            with self.subTest(index=index), self.assertRaises(ValueError):
                capture.capture_summary(payload)

    def test_reject_invalid_samples_and_capture_sizes(self):
        for samples in ([], [True], ["42"], [-0.25], [float("nan")], [float("inf")], [10 ** 400]):
            with self.subTest(samples=samples), self.assertRaises(ValueError):
                capture.capture_summary(capture_bytes([timing_frame(1, samples)]))
        with self.assertRaisesRegex(ValueError, "archive size limit"):
            capture.capture_summary(b" " * (capture.MAX_CAPTURE_BYTES + 1))
        with self.assertRaisesRegex(ValueError, "inflated size limit"):
            capture.capture_summary(capture_bytes([" " * capture._MAX_INFLATED_BYTES], "base64-gzip"))


if __name__ == "__main__":
    unittest.main()

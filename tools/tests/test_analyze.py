"""Unit tests for tools/analyze.py.

Run from the repository root:
    python3 -m unittest discover -s tools/tests -v
"""

import json
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

TOOLS_DIR = Path(__file__).resolve().parents[1]
REPO_ROOT = TOOLS_DIR.parent
ANALYZE = TOOLS_DIR / "analyze.py"
STOCK_DUMP = REPO_ROOT / "audit" / "2026-12-07-nothing-phone-3-stock.json"

sys.path.insert(0, str(TOOLS_DIR))
import analyze  # noqa: E402


def synthetic_characteristics():
    return {
        "android.info.supportedHardwareLevel": 3,
        "android.sync.maxLatency": 0,
        "android.sensor.info.exposureTimeRange": "1000..1000000000",
        "android.sensor.info.maxFrameDuration": 1000000000,
        "android.sensor.info.pixelArraySize": "4096x3072",
        "android.sensor.info.preCorrectionActiveArraySize": "0 0 4096 3072",
        "android.reprocess.maxCaptureStall": 2,
        "android.request.maxNumInputStreams": 1,
        "android.noiseReduction.availableNoiseReductionModes": [0, 1, 4],
        "android.edge.availableEdgeModes": [0, 1, 3],
    }


def synthetic_camera(camera_id="0", capabilities=None, outputs=None, inputs=None):
    sizes = ["4096x3072", "1920x1080", "640x480"]
    if capabilities is None:
        capabilities = [0, 1, 2, 3, 4, 6, 7, 9]
    if outputs is None:
        outputs = {
            "32": ["4096x3072"],
            "34": list(sizes),
            "35": list(sizes),
            "37": ["4096x3072"],
            "256": ["4096x3072"],
        }
    if inputs is None:
        inputs = {
            "34": {"sizes": ["4096x3072"], "validOutputFormats": ["35", "256"]},
            "35": {"sizes": ["4096x3072"], "validOutputFormats": ["35", "256"]},
        }
    return {
        "id": camera_id,
        "physicalCameraIds": [],
        "capabilities": capabilities,
        "streamConfigurations": {
            "outputFormats": outputs,
            "inputFormats": inputs,
            "highSpeedVideoSizes": [],
            "highSpeedVideoFpsRanges": [],
        },
        "characteristics": synthetic_characteristics(),
    }


def synthetic_dump(camera=None):
    camera = camera or synthetic_camera()
    return {
        "schema": 1,
        "generatedAt": "2026-12-07T00:00:00+00:00",
        "device": {
            "manufacturer": "Test",
            "model": "Synthetic",
            "device": "synthetic",
            "sdkInt": 37,
            "release": "17",
            "fingerprint": "test/synthetic",
        },
        "cameraIds": [camera["id"]],
        "cameras": [camera],
    }


def run_analyzer(dump, extra_args=None):
    """Run analyze.py with a dump dict (written to a temp file) or a path."""
    args = [sys.executable, str(ANALYZE)]
    if extra_args:
        args.extend(extra_args)
    tmp = None
    if isinstance(dump, dict):
        tmp = tempfile.NamedTemporaryFile("w", suffix=".json", delete=False, encoding="utf-8")
        json.dump(dump, tmp)
        tmp.close()
        args.append(tmp.name)
    else:
        args.append(str(dump))
    try:
        result = subprocess.run(args, capture_output=True, text=True, check=False)
    finally:
        if tmp is not None:
            Path(tmp.name).unlink()
    return result


def statuses(payload, camera_index=0):
    return {check["id"]: check["status"] for check in payload["cameras"][camera_index]["checks"]}


class StockDumpTest(unittest.TestCase):
    def test_committed_dump_has_no_failures(self):
        result = run_analyzer(STOCK_DUMP, ["--json"])
        self.assertEqual(result.returncode, 0, result.stderr)
        payload = json.loads(result.stdout)
        self.assertEqual(len(payload["cameras"]), 2)
        self.assertTrue(all(camera["kind"] == "logical" for camera in payload["cameras"]))
        for camera in payload["cameras"]:
            self.assertEqual(camera["summary"]["fail"], 0)
            for check in camera["checks"]:
                self.assertIn(check["status"], ("pass", "unknown"))
        self.assertEqual(statuses(payload)["F1"], "pass")
        self.assertEqual(statuses(payload)["L1"], "pass")
        self.assertEqual(statuses(payload)["L2"], "pass")


class SyntheticDumpTest(unittest.TestCase):
    def test_all_pass(self):
        result = run_analyzer(synthetic_dump(), ["--json"])
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        payload = json.loads(result.stdout)
        camera = payload["cameras"][0]
        self.assertEqual(camera["summary"], {"pass": 10, "fail": 0, "unknown": 0})
        for check in camera["checks"]:
            self.assertEqual(check["status"], "pass", check)

    def test_missing_raw_fails_l2(self):
        dump = synthetic_dump(synthetic_camera(
            capabilities=[0, 1, 2, 4, 6, 7, 9],
            outputs={
                "34": ["4096x3072", "1920x1080", "640x480"],
                "35": ["4096x3072", "1920x1080", "640x480"],
                "256": ["4096x3072"],
            },
        ))
        result = run_analyzer(dump, ["--json"])
        self.assertEqual(result.returncode, 1)
        payload = json.loads(result.stdout)
        self.assertEqual(statuses(payload)["L2"], "fail")
        self.assertEqual(statuses(payload)["F1"], "pass")

    def test_missing_yuv_reprocessing_fails_l1(self):
        dump = synthetic_dump(synthetic_camera(
            capabilities=[0, 1, 2, 3, 4, 6, 9],
            inputs={},
        ))
        result = run_analyzer(dump, ["--json"])
        self.assertEqual(result.returncode, 1)
        payload = json.loads(result.stdout)
        self.assertEqual(statuses(payload)["L1"], "fail")
        self.assertEqual(statuses(payload)["F2"], "pass")

    def test_empty_physical_ids_are_not_reported(self):
        result = run_analyzer(STOCK_DUMP, ["--json"])
        payload = json.loads(result.stdout)
        self.assertEqual(len(payload["cameras"]), 2)
        self.assertEqual({camera["kind"] for camera in payload["cameras"]}, {"logical"})
        self.assertEqual({camera["parentId"] for camera in payload["cameras"]}, {None})

    def test_inaccessible_physical_id_is_unknown(self):
        camera = synthetic_camera()
        camera["physicalCameraIds"] = ["2"]
        dump = synthetic_dump(camera)
        result = run_analyzer(dump, ["--json"])
        self.assertEqual(result.returncode, 0, result.stdout)
        payload = json.loads(result.stdout)
        self.assertEqual(len(payload["cameras"]), 2)
        physical = payload["cameras"][1]
        self.assertEqual(physical["kind"], "physical")
        self.assertEqual(physical["parentId"], "0")
        self.assertEqual(physical["summary"], {"pass": 0, "fail": 0, "unknown": 10})
        self.assertIn("not accessible", physical["checks"][0]["detail"])

    def test_unreadable_dump_exits_two(self):
        result = run_analyzer(REPO_ROOT / "does-not-exist.json")
        self.assertEqual(result.returncode, 2)


class HelperTest(unittest.TestCase):
    def test_parse_size_and_range(self):
        self.assertEqual(analyze.parse_size("1920x1080"), (1920, 1080))
        self.assertIsNone(analyze.parse_size("bad"))
        self.assertEqual(analyze.parse_range("1000..2000"), (1000, 2000))
        self.assertIsNone(analyze.parse_range("bad"))

    def test_largest_at_most(self):
        sizes = [(4096, 3072), (1920, 1080), (640, 480), (320, 240)]
        self.assertEqual(analyze.largest_at_most(sizes, (1920, 1080)), (1920, 1080))
        self.assertEqual(analyze.largest_at_most(sizes, (640, 480)), (640, 480))
        self.assertIsNone(analyze.largest_at_most([(4096, 3072)], (640, 480)))


if __name__ == "__main__":
    unittest.main()

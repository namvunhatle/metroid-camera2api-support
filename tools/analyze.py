#!/usr/bin/env python3
"""Evaluate a Camera2 probe dump against the Camera2 LEVEL_3 requirements.

The dump is produced by the probe app (schema v1) and covers every camera ID in
CameraManager.getCameraIdList() plus the physical IDs behind each logical camera.
The checks come from docs/LEVEL3-REQUIREMENTS.md: F1-F6 are the FULL baseline and
L1-L4 are the LEVEL_3 additions.

Each check reports pass, fail, or unknown:
  pass     the dump contains the required metadata
  fail     the dump contradicts the requirement
  unknown  a key is null or missing, or a physical ID has no accessible entry

The stream-combination checks (F6, L3, L4) verify that every required stream is
advertised with a usable size. They cannot prove that the streams can be opened
together: that is a behavioural check (issue #5), noted in each reason.

Exit code:
  0  no check failed (pass and unknown only)
  1  at least one check failed
  2  the dump could not be read or parsed

Standard library only. Python 3.8+.
"""

import argparse
import json
import sys
from dataclasses import dataclass
from pathlib import Path

DEFAULT_DUMP = Path(__file__).resolve().parents[1] / "audit" / "2026-12-07-nothing-phone-3-stock.json"

# android.request.availableCapabilities values.
CAP_MANUAL_SENSOR = 1
CAP_MANUAL_POST_PROCESSING = 2
CAP_RAW = 3
CAP_BURST_CAPTURE = 6
CAP_YUV_REPROCESSING = 7

# Camera stream format codes. The numbers are what StreamConfigurationMap prints;
# 37 is RAW10 in the camera stream namespace (the probe dump confirms the name).
FMT_RAW_SENSOR = 32
FMT_PRIVATE = 34
FMT_YUV_420_888 = 35
FMT_RAW10 = 37
FMT_RAW12 = 38
FMT_JPEG = 256

FORMAT_NAMES = {
    32: "RAW_SENSOR",
    34: "PRIVATE",
    35: "YUV_420_888",
    36: "RAW_PRIVATE",
    37: "RAW10",
    38: "RAW12",
    41: "FLEX_RGB_888",
    42: "FLEX_RGBA_8888",
    256: "JPEG",
    257: "DEPTH_POINT_CLOUD",
    4101: "JPEG/R",
    1144402265: "DEPTH16",
    1212500294: "HEIC",
}

ZSL_NOISE_REDUCTION = 4
ZSL_EDGE = 3

PREVIEW_MAX = (1920, 1080)
SMALL_SIZE = (640, 480)


@dataclass
class Check:
    ident: str
    name: str
    status: str
    detail: str

    def as_dict(self):
        return {
            "id": self.ident,
            "name": self.name,
            "status": self.status,
            "detail": self.detail,
        }


def format_name(code):
    return FORMAT_NAMES.get(code, "UNKNOWN(%d)" % code)


def parse_size(text):
    """Parse "1920x1080" into (1920, 1080); return None when malformed."""
    try:
        width, height = str(text).lower().split("x", 1)
        return int(width), int(height)
    except (AttributeError, TypeError, ValueError):
        return None


def parse_size_list(values):
    sizes = []
    for value in values or []:
        size = parse_size(value)
        if size is not None:
            sizes.append(size)
    return sizes


def parse_rect(text):
    """Parse a flattened Rect ("0 0 4096 3072") into (width, height)."""
    try:
        parts = [int(part) for part in str(text).split()]
    except (TypeError, ValueError):
        return None
    if len(parts) != 4:
        return None
    return parts[2] - parts[0], parts[3] - parts[1]


def parse_range(text):
    """Parse an Android Range string ("30750..33794162826")."""
    try:
        low, high = str(text).split("..", 1)
        return int(low), int(high)
    except (AttributeError, TypeError, ValueError):
        return None


def max_size(sizes):
    if not sizes:
        return None
    return max(sizes, key=lambda size: size[0] * size[1])


def largest_at_most(sizes, limit):
    """Largest supported size that is not bigger than limit, or None."""
    fitting = [size for size in sizes if size[0] <= limit[0] and size[1] <= limit[1]]
    return max_size(fitting)


def size_text(size):
    return "%dx%d" % size if size else "none"


class CameraView:
    """Uniform access to a logical or physical camera entry in the dump."""

    def __init__(self, kind, camera_id, parent_id, entry):
        self.kind = kind
        self.id = str(camera_id)
        self.parent_id = parent_id
        self.entry = entry if isinstance(entry, dict) else {}
        self.error = self.entry.get("error")
        characteristics = self.entry.get("characteristics")
        self.characteristics = characteristics if isinstance(characteristics, dict) else {}
        streams = self.entry.get("streamConfigurations")
        self.streams = streams if isinstance(streams, dict) else {}
        capabilities = self.entry.get("capabilities")
        self.capabilities = capabilities if isinstance(capabilities, list) else None

    @property
    def accessible(self):
        return not self.error and bool(self.entry)

    def characteristic(self, key):
        return self.characteristics.get(key)

    def output_sizes(self, code):
        formats = self.streams.get("outputFormats")
        if not isinstance(formats, dict):
            return []
        return parse_size_list(formats.get(str(code)))

    def input_entry(self, code):
        formats = self.streams.get("inputFormats")
        if not isinstance(formats, dict):
            return None
        entry = formats.get(str(code))
        return entry if isinstance(entry, dict) else None

    def input_sizes(self, code):
        entry = self.input_entry(code)
        if entry is None:
            return []
        sizes = parse_size_list(entry.get("sizes"))
        if not sizes:
            # Older schema: inputFormats maps code straight to a size list.
            sizes = parse_size_list(entry) if isinstance(entry, list) else []
        return sizes

    def input_valid_outputs(self, code):
        entry = self.input_entry(code)
        if entry is None:
            return None
        outputs = entry.get("validOutputFormats")
        return outputs if isinstance(outputs, list) else None

    def all_input_codes(self):
        formats = self.streams.get("inputFormats")
        if not isinstance(formats, dict):
            return []
        codes = []
        for code in formats.keys():
            try:
                codes.append(int(code))
            except (TypeError, ValueError):
                continue
        return codes

    def has_capability(self, capability):
        return capability in (self.capabilities or [])


def unknown_checks(reason):
    names = [
        ("F1", "BURST_CAPTURE (6)"),
        ("F2", "sync.maxLatency == 0"),
        ("F3", "MANUAL_SENSOR (1)"),
        ("F4", "MANUAL_POST_PROCESSING (2)"),
        ("F5", "exposureTimeRange + maxFrameDuration"),
        ("F6", "FULL stream table"),
        ("L1", "YUV_REPROCESSING (7)"),
        ("L2", "RAW (3)"),
        ("L3", "LEVEL_3 regular stream table"),
        ("L4", "LEVEL_3 reprocessable stream table"),
    ]
    return [Check(ident, name, "unknown", reason) for ident, name in names]


def check_capability(view, capability, ident, name):
    if view.capabilities is None:
        return Check(ident, name, "unknown", "request.availableCapabilities missing")
    if capability in view.capabilities:
        return Check(ident, name, "pass", "capability %d present" % capability)
    return Check(ident, name, "fail", "capability %d missing (observed: %s)"
                 % (capability, view.capabilities))


def check_f2(view):
    value = view.characteristic("android.sync.maxLatency")
    if value is None:
        return Check("F2", "sync.maxLatency == 0", "unknown", "android.sync.maxLatency is null or missing")
    if value == 0:
        return Check("F2", "sync.maxLatency == 0", "pass", "maxLatency=0 (PER_FRAME_CONTROL)")
    return Check("F2", "sync.maxLatency == 0", "fail", "maxLatency=%s, expected 0" % value)


def check_f5(view):
    name = "exposureTimeRange + maxFrameDuration"
    exposure = view.characteristic("android.sensor.info.exposureTimeRange")
    duration = view.characteristic("android.sensor.info.maxFrameDuration")
    if exposure is None or duration is None:
        missing = []
        if exposure is None:
            missing.append("exposureTimeRange")
        if duration is None:
            missing.append("maxFrameDuration")
        return Check("F5", name, "unknown", "missing: %s" % ", ".join(missing))
    bounds = parse_range(exposure)
    if bounds is None:
        return Check("F5", name, "unknown", "unparsable exposureTimeRange %r" % exposure)
    low, high = bounds
    if high <= low or duration <= 0:
        return Check("F5", name, "fail",
                     "exposureTimeRange=%s, maxFrameDuration=%s" % (exposure, duration))
    return Check("F5", name, "pass",
                 "exposureTimeRange=%s, maxFrameDuration=%s" % (exposure, duration))


def stream_requirement(view, code, kind):
    """Resolve a required stream. Returns the selected size or None."""
    sizes = view.output_sizes(code)
    if not sizes:
        return None
    if kind == "max":
        return max_size(sizes)
    if kind == "preview":
        return largest_at_most(sizes, PREVIEW_MAX)
    if kind == "small":
        return largest_at_most(sizes, SMALL_SIZE)
    if isinstance(kind, tuple):
        return largest_at_most(sizes, kind)
    return None


def required_streams_description(requirement):
    code, kind = requirement
    if isinstance(kind, tuple):
        kind_text = "%dx%d" % kind
    elif kind == "max":
        kind_text = "MAXIMUM"
    elif kind == "preview":
        kind_text = "PREVIEW"
    elif kind == "small":
        kind_text = "640x480"
    else:
        kind_text = str(kind)
    return "%s %s" % (format_name(code), kind_text)


def check_stream_set(view, ident, name, requirements, note):
    if not isinstance(view.streams.get("outputFormats"), dict):
        return Check(ident, name, "unknown", "streamConfigurations.outputFormats missing")
    missing = []
    for requirement in requirements:
        size = stream_requirement(view, requirement[0], requirement[1])
        if size is None:
            missing.append(required_streams_description(requirement))
    if missing:
        return Check(ident, name, "fail", "missing: %s" % ", ".join(missing))
    return Check(ident, name, "pass", note)


def check_f6(view):
    requirements = [
        (FMT_PRIVATE, "preview"),
        (FMT_PRIVATE, "max"),
        (FMT_YUV_420_888, "preview"),
        (FMT_YUV_420_888, "max"),
        (FMT_JPEG, "max"),
    ]
    return check_stream_set(
        view, "F6", "FULL stream table", requirements,
        "PRIV/YUV PREVIEW+MAXIMUM and JPEG MAXIMUM present; simultaneous sessions not verified",
    )


def check_l1(view):
    name = "YUV_REPROCESSING (7)"
    if view.capabilities is None:
        return Check("L1", name, "unknown", "request.availableCapabilities missing")
    if CAP_YUV_REPROCESSING not in view.capabilities:
        return Check("L1", name, "fail", "capability 7 missing")

    failures = []
    unknowns = []

    max_inputs = view.characteristic("android.request.maxNumInputStreams")
    if max_inputs is None:
        unknowns.append("maxNumInputStreams missing")
    elif max_inputs != 1:
        failures.append("maxNumInputStreams=%s, expected 1" % max_inputs)

    yuv_outputs = view.output_sizes(FMT_YUV_420_888)
    yuv_inputs = view.input_sizes(FMT_YUV_420_888)
    if not view.streams.get("outputFormats"):
        unknowns.append("outputFormats missing")
    elif not yuv_outputs:
        failures.append("YUV_420_888 is not an output format")
    if not view.streams.get("inputFormats"):
        unknowns.append("inputFormats missing")
    elif not yuv_inputs:
        failures.append("YUV_420_888 is not an input format")

    input_codes = view.all_input_codes()
    if input_codes:
        for code in input_codes:
            outputs = view.input_valid_outputs(code)
            if not outputs:
                failures.append("input %s has no valid output formats" % format_name(code))
            sizes = view.input_sizes(code)
            for size in sizes:
                if size not in yuv_outputs:
                    failures.append("input %s size %s is not a YUV_420_888 output"
                                    % (format_name(code), size_text(size)))

    yuv_valid = view.input_valid_outputs(FMT_YUV_420_888) or []
    if view.input_entry(FMT_YUV_420_888) is not None:
        if str(FMT_YUV_420_888) not in yuv_valid and FMT_YUV_420_888 not in yuv_valid:
            failures.append("YUV_420_888 input cannot produce YUV_420_888 output")
        if str(FMT_JPEG) not in yuv_valid and FMT_JPEG not in yuv_valid:
            failures.append("YUV_420_888 input cannot produce JPEG output")

    max_yuv = max_size(yuv_outputs)
    max_jpeg = max_size(view.output_sizes(FMT_JPEG))
    if max_yuv and max_jpeg and max_yuv != max_jpeg:
        failures.append("max YUV %s != max JPEG %s" % (size_text(max_yuv), size_text(max_jpeg)))

    stall = view.characteristic("android.reprocess.maxCaptureStall")
    if stall is None:
        unknowns.append("reprocess.maxCaptureStall missing")

    noise_modes = view.characteristic("android.noiseReduction.availableNoiseReductionModes")
    edge_modes = view.characteristic("android.edge.availableEdgeModes")
    if not isinstance(noise_modes, list):
        unknowns.append("noiseReduction modes missing")
    elif ZSL_NOISE_REDUCTION not in noise_modes:
        failures.append("noise reduction ZERO_SHUTTER_LAG (4) missing")
    if not isinstance(edge_modes, list):
        unknowns.append("edge modes missing")
    elif ZSL_EDGE not in edge_modes:
        failures.append("edge ZERO_SHUTTER_LAG (3) missing")

    if failures:
        return Check("L1", name, "fail", "; ".join(failures))
    if unknowns:
        return Check("L1", name, "unknown", "; ".join(unknowns))
    return Check("L1", name, "pass",
                 "maxNumInputStreams=1; YUV input/output; max %s; stall=%s; ZSL modes listed"
                 % (size_text(max_yuv), stall))


def check_l2(view):
    name = "RAW (3)"
    if view.capabilities is None:
        return Check("L2", name, "unknown", "request.availableCapabilities missing")
    if CAP_RAW not in view.capabilities:
        return Check("L2", name, "fail", "capability 3 missing")

    raw_sizes = view.output_sizes(FMT_RAW_SENSOR)
    raw_max = max_size(raw_sizes)
    if not view.streams.get("outputFormats"):
        return Check("L2", name, "unknown", "streamConfigurations.outputFormats missing")
    if raw_max is None:
        return Check("L2", name, "fail", "RAW_SENSOR (32) is not an output format")

    pixel_array = parse_rect(view.characteristic("android.sensor.info.pixelArraySize"))
    pre_correction = parse_rect(
        view.characteristic("android.sensor.info.preCorrectionActiveArraySize"))
    if raw_max not in (pixel_array, pre_correction):
        return Check("L2", name, "fail",
                     "max RAW %s != pixelArray %s / preCorrection %s"
                     % (size_text(raw_max), size_text(pixel_array), size_text(pre_correction)))

    raw10 = max_size(view.output_sizes(FMT_RAW10))
    raw12 = max_size(view.output_sizes(FMT_RAW12))
    extras = []
    if raw10:
        extras.append("RAW10 max %s" % size_text(raw10))
    if raw12:
        extras.append("RAW12 max %s" % size_text(raw12))
    suffix = "; " + ", ".join(extras) if extras else ""
    return Check("L2", name, "pass",
                 "RAW_SENSOR max %s matches pixel array%s" % (size_text(raw_max), suffix))


def check_l3(view):
    requirements = [
        (FMT_PRIVATE, "preview"),
        (FMT_PRIVATE, "small"),
        (FMT_YUV_420_888, "max"),
        (FMT_JPEG, "max"),
        (FMT_RAW_SENSOR, "max"),
    ]
    return check_stream_set(
        view, "L3", "LEVEL_3 regular stream table", requirements,
        "PRIV PREVIEW+640x480 with YUV/JPEG/RAW MAXIMUM present; simultaneous sessions not verified",
    )


def check_l4(view):
    name = "LEVEL_3 reprocessable stream table"
    if not isinstance(view.streams.get("inputFormats"), dict):
        return Check("L4", name, "unknown", "streamConfigurations.inputFormats missing")

    failures = []
    input_codes = view.all_input_codes()
    input_max = {}
    for code in input_codes:
        sizes = view.input_sizes(code)
        if sizes:
            input_max[code] = max_size(sizes)
    if FMT_YUV_420_888 not in input_max:
        failures.append("YUV_420_888 MAXIMUM input missing")
    # PRIVATE input is required only if PRIVATE reprocessing is supported.
    if view.has_capability(4) and FMT_PRIVATE not in input_max:
        failures.append("PRIVATE MAXIMUM input missing")

    requirements = [
        (FMT_YUV_420_888, "max"),
        (FMT_PRIVATE, "preview"),
        (FMT_PRIVATE, "small"),
        (FMT_RAW_SENSOR, "max"),
        (FMT_JPEG, "max"),
    ]
    if isinstance(view.streams.get("outputFormats"), dict):
        for code, kind in requirements:
            if stream_requirement(view, code, kind) is None:
                failures.append("output %s missing" % required_streams_description((code, kind)))
    else:
        failures.append("outputFormats missing")

    if failures:
        return Check("L4", name, "fail", "; ".join(failures))
    return Check("L4", name, "pass",
                 "YUV input MAXIMUM with YUV/PRIV/RAW/JPEG outputs present; "
                 "simultaneous sessions not verified")


def analyze_camera(view):
    if not view.accessible:
        reason = view.error or "no entry in the dump (physical ID not accessible)"
        return unknown_checks(reason)

    checks = [
        check_capability(view, CAP_BURST_CAPTURE, "F1", "BURST_CAPTURE (6)"),
        check_f2(view),
        check_capability(view, CAP_MANUAL_SENSOR, "F3", "MANUAL_SENSOR (1)"),
        check_capability(view, CAP_MANUAL_POST_PROCESSING, "F4", "MANUAL_POST_PROCESSING (2)"),
        check_f5(view),
        check_f6(view),
        check_l1(view),
        check_l2(view),
        check_l3(view),
        check_l4(view),
    ]
    return checks


def build_views(data):
    views = []
    cameras = data.get("cameras")
    if not isinstance(cameras, list):
        return views
    for camera in cameras:
        if not isinstance(camera, dict):
            continue
        camera_id = camera.get("id", "?")
        views.append(CameraView("logical", camera_id, None, camera))

        physical = camera.get("physicalCameras")
        physical = physical if isinstance(physical, dict) else {}
        for physical_id in camera.get("physicalCameraIds") or []:
            views.append(CameraView("physical", physical_id, camera_id, physical.get(str(physical_id))))
        for physical_id, entry in physical.items():
            if str(physical_id) in [str(item) for item in camera.get("physicalCameraIds") or []]:
                continue
            views.append(CameraView("physical", physical_id, camera_id, entry))
    return views


def summarize(checks):
    summary = {"pass": 0, "fail": 0, "unknown": 0}
    for check in checks:
        summary[check.status] += 1
    return summary


def print_text(data, views, results):
    device = data.get("device") or {}
    label = " ".join(part for part in [device.get("manufacturer"), device.get("model")] if part)
    if label:
        print("Device: %s (Android %s, SDK %s)"
              % (label, device.get("release", "?"), device.get("sdkInt", "?")))
    print("Dump: schema %s, generatedAt %s" % (data.get("schema", "?"), data.get("generatedAt", "?")))
    print()

    total = {"pass": 0, "fail": 0, "unknown": 0}
    for view in views:
        checks = results[view.id + "|" + str(view.parent_id)]
        if view.kind == "physical":
            header = "Camera %s (physical, behind logical %s)" % (view.id, view.parent_id)
        else:
            header = "Camera %s (logical)" % view.id
        level = view.characteristic("android.info.supportedHardwareLevel")
        if level is not None:
            header += " - supportedHardwareLevel=%s" % level
        print(header)
        for check in checks:
            print("  %-3s %-42s %-7s %s"
                  % (check.ident, check.name, check.status.upper(), check.detail))
        summary = summarize(checks)
        for status in total:
            total[status] += summary[status]
        print("  %s: %d pass, %d fail, %d unknown"
              % ("Result", summary["pass"], summary["fail"], summary["unknown"]))
        print()

    print("Total: %d camera(s), %d pass, %d fail, %d unknown"
          % (len(views), total["pass"], total["fail"], total["unknown"]))
    if total["fail"]:
        print("FAIL: at least one requirement is contradicted by the dump")
    else:
        print("OK: no requirement failed (unknown rows need more data or behavioural checks)")


def print_json(data, views, results, exit_code):
    payload = {
        "schema": data.get("schema"),
        "generatedAt": data.get("generatedAt"),
        "device": data.get("device"),
        "cameras": [],
        "exitCode": exit_code,
    }
    for view in views:
        checks = results[view.id + "|" + str(view.parent_id)]
        payload["cameras"].append({
            "id": view.id,
            "kind": view.kind,
            "parentId": view.parent_id,
            "checks": [check.as_dict() for check in checks],
            "summary": summarize(checks),
        })
    print(json.dumps(payload, indent=2, sort_keys=True))


def main(argv=None):
    parser = argparse.ArgumentParser(
        description="Evaluate a Camera2 probe dump against the LEVEL_3 requirement checklist.",
        epilog=(
            "Exit code 0: no check failed (pass and unknown only). "
            "Exit code 1: at least one check failed. "
            "Exit code 2: the dump could not be read or parsed."
        ),
    )
    parser.add_argument(
        "dump",
        nargs="?",
        default=str(DEFAULT_DUMP),
        help="path to the probe JSON dump (default: audit/2026-12-07-nothing-phone-3-stock.json)",
    )
    parser.add_argument(
        "--json",
        action="store_true",
        help="print machine-readable JSON instead of the table",
    )
    args = parser.parse_args(argv)

    try:
        with open(args.dump, "r", encoding="utf-8") as handle:
            data = json.load(handle)
    except OSError as error:
        print("analyze: cannot read %s: %s" % (args.dump, error), file=sys.stderr)
        return 2
    except json.JSONDecodeError as error:
        print("analyze: %s is not valid JSON: %s" % (args.dump, error), file=sys.stderr)
        return 2

    if not isinstance(data, dict):
        print("analyze: %s does not contain a JSON object" % args.dump, file=sys.stderr)
        return 2

    schema = data.get("schema")
    if schema != 1:
        print("analyze: warning: unknown dump schema %r (expected 1)" % (schema,), file=sys.stderr)

    views = build_views(data)
    if not views:
        print("analyze: %s contains no cameras" % args.dump, file=sys.stderr)
        return 2

    results = {}
    for view in views:
        results[view.id + "|" + str(view.parent_id)] = analyze_camera(view)

    exit_code = 1 if any(check.status == "fail"
                         for checks in results.values() for check in checks) else 0
    if args.json:
        print_json(data, views, results, exit_code)
    else:
        print_text(data, views, results)
    return exit_code


if __name__ == "__main__":
    sys.exit(main())

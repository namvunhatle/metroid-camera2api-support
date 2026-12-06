# Camera2 LEVEL_3 requirements

What a camera ID must actually provide to report `INFO_SUPPORTED_HARDWARE_LEVEL_3`, and how this
project proves it from the probe dump.

Status: first version, sourced from the Android 17 framework source
(`android-17.0.0_r1`), the API reference and the Android 17 CDD, for a Nothing OS 5.0
(Android 17, API 37) device. The level definitions are unchanged from Android 15; every row
names its source.
Where the public sources do not give a numeric bound, the row links to the key that defines it
instead of inventing one.

## Level values as reported

From `CameraMetadata.java` (Android 17). The values are not ordered below `LEVEL_3`, so compare
levels by the sequence `LEGACY < LIMITED < FULL < LEVEL_3`, never by integer.

| Constant | Value | Meaning |
|---|---|---|
| `LIMITED` | 0 | baseline feature set |
| `FULL` | 1 | per-frame manual control, high-rate capture |
| `LEGACY` | 2 | Camera1-compatible mode, below LIMITED |
| `LEVEL_3` | 3 | FULL + YUV reprocessing + RAW + extra stream combinations |
| `EXTERNAL` | 4 | external camera; close to LIMITED, not part of the chain above |

## FULL baseline (LEVEL_3 is a strict superset)

| ID | Requirement | Source | Probe check |
|---|---|---|---|
| F1 | `BURST_CAPTURE` capability (value 6) | `CameraMetadata.java`, `INFO_SUPPORTED_HARDWARE_LEVEL_FULL` javadoc | `request.availableCapabilities` contains 6 |
| F2 | Per-frame control: `SYNC_MAX_LATENCY == PER_FRAME_CONTROL` (0) | same | `android.sync.maxLatency == 0` |
| F3 | `MANUAL_SENSOR` capability (value 1) | same | capability contains 1 |
| F4 | `MANUAL_POST_PROCESSING` capability (value 2) | same | capability contains 2 |
| F5 | Required `SENSOR_INFO_EXPOSURE_TIME_RANGE` and `SENSOR_INFO_MAX_FRAME_DURATION` | same; ranges defined in the key javadocs | both keys present and ranges meet the documented bounds |
| F6 | Stream combinations from the FULL table, on top of LEGACY and LIMITED tables | `CameraDevice` reference, "FULL-level additional guaranteed configurations" | host-side check of `scaler.streamConfigurationMap` |

### What the FULL capabilities promise

- **BURST_CAPTURE** (6): `SYNC_MAX_LATENCY` is 0..4 inclusive; `CONTROL_AE_LOCK_AVAILABLE` and
  `CONTROL_AWB_LOCK_AVAILABLE` are `true`, so a burst with both locks on yields consistent output.
- **MANUAL_SENSOR** (1): per-frame control of `SENSOR_EXPOSURE_TIME`, `SENSOR_FRAME_DURATION`,
  `SENSOR_SENSITIVITY`, the sensor ranges, and AWB lock; every supported size/format combination
  reports a min frame duration greater than zero.
- **MANUAL_POST_PROCESSING** (2): manual tonemap (`TONEMAP_CURVE`, `TONEMAP_MODE`,
  `TONEMAP_GAMMA`, `TONEMAP_PRESET_CURVE`, `TONEMAP_MAX_CURVE_POINTS`), manual white balance
  (`COLOR_CORRECTION_TRANSFORM`, `COLOR_CORRECTION_GAINS`), lens shading control, aberration
  control when available, and AWB lock.

## LEVEL_3 additions

| ID | Requirement | Source | Probe check |
|---|---|---|---|
| L1 | `YUV_REPROCESSING` capability (value 7) | `CameraMetadata.java`, `INFO_SUPPORTED_HARDWARE_LEVEL_3` javadoc | capability contains 7 |
| L2 | `RAW` capability (value 3) | same | capability contains 3 |
| L3 | Two additional regular stream combinations | `CameraDevice` reference, "LEVEL-3 additional guaranteed configurations" | host-side check of the stream map |
| L4 | Two additional reprocessable stream combinations | `CameraDevice` reference, "LEVEL-3 additional guaranteed configurations for creating a reprocessable capture session" | host-side check of input formats and sizes |
| L5 | Report the level truthfully, including capabilities | CDD 7.5.4 `[C-0-7]`, `[C-0-8]` | manual review against the rest of this list |

### What YUV_REPROCESSING (7) promises

- `REQUEST_MAX_NUM_INPUT_STREAMS == 1`.
- `YUV_420_888` is both an input and an output format.
- `getValidOutputFormatsForInput()` is non-empty for every input format.
- Every input size is also an output size for `YUV_420_888`.
- Using `YUV_420_888` does not drop the frame rate.
- `YUV_420_888` can be reprocessed into `YUV_420_888` and `JPEG`.
- Maximum YUV resolution equals maximum JPEG resolution.
- `REPROCESS_MAX_CAPTURE_STALL` is reported.
- `NOISE_REDUCTION_AVAILABLE_NOISE_REDUCTION_MODES` and `EDGE_AVAILABLE_EDGE_MODES` both list
  `ZERO_SHUTTER_LAG`.

### What RAW (3) promises

- `RAW_SENSOR` is an output format.
- Maximum RAW resolution equals `SENSOR_INFO_PIXEL_ARRAY_SIZE` or
  `SENSOR_INFO_PRE_CORRECTION_ACTIVE_ARRAY_SIZE`.
- The DNG-related optional metadata is reported.

Because RAW requires a Bayer sensor, a camera ID without one cannot legitimately report
`LEVEL_3`. This is the first constraint to check on the physical IDs of a device.

CDD 17 also ties the level to the declared Media Performance Class for primary cameras
(`[7.5/H-1-3]`): a device must meet the level required for the MPC level it reports. The
per-level definitions still come from the SDK; the CDD itself only requires truthful reporting
(`[C-0-7]`, `[C-0-8]`).

## Guaranteed stream configurations

Sizes mean "the listed size or anything smaller from `getOutputSizes` for that target".
`PREVIEW`/`RECORD` come from `StreamConfigurationMap`; `MAXIMUM` is the largest advertised size
for that format.

### Regular sessions (LEVEL_3 rows, in addition to FULL and RAW tables)

| Target 1 | Target 2 | Target 3 | Target 4 |
|---|---|---|---|
| `PRIV` `PREVIEW` | `PRIV` `640x480` | `YUV` `MAXIMUM` | `RAW` `MAXIMUM` |
| `PRIV` `PREVIEW` | `PRIV` `640x480` | `JPEG` `MAXIMUM` | `RAW` `MAXIMUM` |

### Reprocessable sessions (LEVEL_3 rows, in addition to FULL and reprocessing tables)

| Input | Target 1 | Target 2 | Target 3 | Target 4 | Target 5 |
|---|---|---|---|---|---|
| `YUV` `MAXIMUM` | `YUV` `MAXIMUM` | `PRIV` `PREVIEW` | `PRIV` `640x480` | `RAW` `MAXIMUM` | — |
| `PRIV`/`YUV` `MAXIMUM` | Same as input `MAXIMUM` | `PRIV` `PREVIEW` | `PRIV` `640x480` | `RAW` `MAXIMUM` | `JPEG` `MAXIMUM` |

The FULL, LIMITED, LEGACY, RAW and BURST tables are inherited; they are quoted in the
`CameraDevice` reference linked below.

## Physical camera IDs

- A logical camera's `getPhysicalCameraIds()` may list IDs that are not in
  `CameraManager.getCameraIdList()`. Starting at API 29, an ID outside that list can only be
  used as part of the logical camera.
- The hardware level is a property of each camera ID, not of the logical group. A logical ID
  reporting `LEVEL_3` says nothing about its physical IDs.
- For a physical ID that is not in `getCameraIdList()`, the meaningful question is not "can it be
  opened standalone" but "which guarantees does it provide when used through the logical camera":
  reprocessing input, `MAXIMUM` streams, RAW.
- RAW and YUV reprocessing are the hard gates. If a physical sensor has no RAW output, the honest
  ceiling for that ID is FULL, not LEVEL_3.

## How this project verifies each row

1. The probe app dumps capabilities, every characteristics key by name, and the stream
   configuration map for every camera ID and physical ID (issue #2).
2. A host-side analyzer compares the dump with the rows above and marks each row pass, fail or
   unknown (planned).
3. Behavioural checks — actually creating the sessions, capturing RAW, reprocessing YUV — are
   the validation stage (issue #5). Characteristics alone cannot prove that a guarantee is
   delivered.

Note on CTS: Android 13, 14, 15 and 17 CTS do not contain a `Camera2Level3Test` class. The level
guarantees are spread across several camera CTS classes (for example `StaticMetadataTest`,
`BurstCaptureTest`, `ReprocessCaptureTest`, `StillCaptureTest`, `CaptureRequestTest`,
`CaptureResultTest`). Issue #5 pins down which ones to run on the device.

## Sources

- `INFO_SUPPORTED_HARDWARE_LEVEL_*` javadoc and capability definitions:
  https://android.googlesource.com/platform/frameworks/base/+/refs/tags/android-17.0.0_r1/core/java/android/hardware/camera2/CameraMetadata.java
- Camera2 API reference, `CameraCharacteristics`:
  https://developer.android.com/reference/android/hardware/camera2/CameraCharacteristics
- Guaranteed stream configuration tables:
  https://developer.android.com/reference/android/hardware/camera2/CameraDevice#level-3-additional-guaranteed-configurations
- Android 17 CDD, camera section 7.5.4:
  https://source.android.com/docs/compatibility/17/android-17-cdd

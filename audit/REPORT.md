# Stock audit — Nothing Phone (3)

- Date: 2026-12-07
- Device: Nothing A024 ("Metroid"), SM8735 (`sun`)
- OS: Nothing OS 5.0, Android 17 (SDK 37)
- Build: `Nothing/Metroid/Metroid:17/CQ2A.260522.002-CP2A.260605.016/2609242115:user/release-keys`
- Probe: app schema v1, CAMERA granted, captured with the build from PR #10 (adds the input
  formats and the runtime CAMERA request)
- Raw dump: `2026-12-07-nothing-phone-3-stock.json`

## What an app sees

`CameraManager.getCameraIdList()` returns `["0", "1"]`.

| ID | Facing | Level | Capabilities | Physical IDs |
|---|---|---|---|---|
| 0 | back | LEVEL_3 | BACKWARD_COMPATIBLE, CONSTRAINED_HIGH_SPEED_VIDEO, RAW, YUV_REPROCESSING, PRIVATE_REPROCESSING, READ_SENSOR_SETTINGS, MANUAL_SENSOR, BURST_CAPTURE, MANUAL_POST_PROCESSING, STREAM_USE_CASE, DYNAMIC_RANGE_TEN_BIT, COLOR_SPACE_PROFILES | none |
| 1 | front | LEVEL_3 | BACKWARD_COMPATIBLE, RAW, YUV_REPROCESSING, PRIVATE_REPROCESSING, READ_SENSOR_SETTINGS, MANUAL_SENSOR, BURST_CAPTURE, MANUAL_POST_PROCESSING, STREAM_USE_CASE, DYNAMIC_RANGE_TEN_BIT, COLOR_SPACE_PROFILES | none |

Both report `SYNC_MAX_LATENCY = 0`, `REPROCESS_MAX_CAPTURE_STALL = 2`, RAW and YUV
reprocessing. Back: JPEG/YUV/RAW up to 4096x3072. Front: up to 4080x3072.

## What the HAL exposes

`dumpsys media.camera` shows five camera devices. Every one reports `LEVEL_3`.

| HAL device | Facing | Level | Nothing typeid | Logical multi-camera | physicalIds |
|---|---|---|---|---|---|
| 0 | back | LEVEL_3 | 0 0 | no | — |
| 1 | front | LEVEL_3 | 1 3 | no | — |
| 2 | back | LEVEL_3 | 2 1 | no | — |
| 3 | back | LEVEL_3 | 3 2 | no | — |
| 4 | back | LEVEL_3 | 20 0 | yes | payload rendered as `[2 0 3]` (byte[6]); the exact IDs need confirmation from an allowlisted client |

The camera service exposes only HAL devices 0 and 1 to third-party apps: app ID 0 matches HAL
device 0 (same capability set, including `CONSTRAINED_HIGH_SPEED_VIDEO`), app ID 1 matches HAL
device 1.

## Findings

1. **Every HAL device already declares LEVEL_3**, including RAW and YUV reprocessing. The
   metadata goal of this repository is therefore already met for the sensors this device ships;
   what remains is exposure and behavioural validation.
2. **The logical multi-camera and the auxiliary back cameras are hidden from third-party apps.**
   HAL devices 2, 3 and 4 are not in `getCameraIdList()`; `getPhysicalCameraIds()` returns empty
   on the visible cameras; `android.logicalMultiCamera.physicalIds` is absent from app-visible
   metadata. Granting CAMERA changed nothing: capabilities and physical IDs were identical before
   and after.
3. **Likely gate:** `vendor.camera.aux.packagelist` is
   `org.codeaurora.snapcam,com.nothing.camera,com.nothing.ois.cal,com.tools.cit,com.tools.runin`.
   Our package is not on it. Whether changing it exposes IDs 2-4 needs root, a cameraserver
   restart and a test; not verified yet.
4. The `su` binary is not reachable from `adb shell` (`su: inaccessible or not found`) and no
   root manager package is visible. Root access has to be confirmed before the override test.

## Checklist status (metadata only, app-visible IDs)

| Check | ID 0 | ID 1 | Evidence |
|---|---|---|---|
| F1 BURST_CAPTURE | pass | pass | capability 6 |
| F2 `SYNC_MAX_LATENCY == PER_FRAME_CONTROL` | pass | pass | 0 |
| F3 MANUAL_SENSOR | pass | pass | capability 1 |
| F4 MANUAL_POST_PROCESSING | pass | pass | capability 2 |
| F5 exposure range and max frame duration | pass (present) | pass (present) | `30750..33794162826`, `33794715822`; `21124..480321020`, `480394313` |
| F6 FULL stream table | not evaluated | not evaluated | needs the analyzer (#9) |
| L1 YUV_REPROCESSING | pass (metadata) | pass (metadata) | capability 7; YUV_420_888 input → YUV/JPEG outputs; stall 2; ZSL modes listed |
| L2 RAW | pass (metadata) | pass (metadata) | capability 3; RAW_SENSOR and RAW10 sizes |
| L3/L4 LEVEL_3 stream tables | not evaluated | not evaluated | needs the analyzer (#9) |
| L5 truthful reporting | unknown | unknown | behavioural checks (#5) |

Physical IDs 2 and 3 are not reachable by apps, so their rows stay `unknown` even though the HAL
metadata says LEVEL_3.

## Next

- Confirm how root is provided on this device, then test the `vendor.camera.aux.packagelist`
  override (issue #4).
- Build the host-side analyzer (#9) to evaluate F6, L3 and L4 from this dump.
- Run behavioural validation (#5) on IDs 0 and 1 while the hidden cameras are unresolved.

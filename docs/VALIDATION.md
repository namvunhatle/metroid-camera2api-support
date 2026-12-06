# Validating Camera2 LEVEL_3

How to prove that a camera ID **delivers** the LEVEL_3 guarantees, not only that it reports
`INFO_SUPPORTED_HARDWARE_LEVEL_3`. This is the validation gate for every later override
(issue #5). The requirement matrix itself lives in
[`LEVEL3-REQUIREMENTS.md`](LEVEL3-REQUIREMENTS.md); this document maps each row to the Android 17
CTS test that checks it, explains how to run those tests, and adds the behavioural checks that CTS
does not cover.

Scope: Nothing Phone (3) A024, Nothing OS 5.0, Android 17 (SDK 37), stock build
`Nothing/Metroid/Metroid:17/CQ2A.260522.002-CP2A.260605.016/2609242115:user/release-keys`.
Sources were read at AOSP tag `android-17.0.0_r1`.

## 1. What CTS actually checks

Android 17 CTS has **no `Camera2Level3Test` class**. The LEVEL_3 guarantees are spread across
several `CtsCameraTestCases` classes. The table below maps each requirement row to the test that
checks it and states what that test actually asserts.

Terminology: a test **covers** a row when it would fail if the guarantee were not delivered. A
test that only logs a metric, or that is skipped by the device, does not cover the row.

| Row | Requirement | Primary CTS test(s) at `android-17.0.0_r1` | What the test asserts | Coverage notes |
|---|---|---|---|---|
| F1 | `BURST_CAPTURE` capability | `StaticMetadataTest#testHwSupportedLevel`; `ExtendedCameraCharacteristicsTest#testStaticBurstCharacteristics`; `BurstCaptureTest#testYuvBurst`, `#testJpegBurst` | FULL/LEVEL_3 reports capability 6; a burst-capable camera has max YUV >= max JPEG, a fast YUV size, an AE FPS range that can sustain it, `SYNC_MAX_LATENCY` in 0..4, and AE/AWB lock; then real 100-frame YUV and 10-frame JPEG bursts are captured | `BurstCaptureTest` is non-LEGACY gated, not FULL gated, but on a LEVEL_3 camera it runs. RAW bursts are covered separately by `BurstCaptureRawTest` (FULL gated). |
| F2 | Per-frame control (`SYNC_MAX_LATENCY == 0`) | `StaticMetadataTest#testHwSupportedLevel`; `ExtendedCameraCharacteristicsTest#testStaticBurstCharacteristics`; `CaptureRequestTest#testAeModeAndLock` | FULL/LEVEL_3 requires `isPerFrameControlSupported()`, which is exactly `SYNC_MAX_LATENCY == PER_FRAME_CONTROL` (`StaticMetadata.java:322-324`); the burst test allows 0..4 for BURST; the AE test changes manual exposure/sensitivity per capture and checks the results | The static test is the strict `== 0` check. The behavioural test proves one manual control path, not every key, changes per frame. |
| F3 | `MANUAL_SENSOR` capability | `StaticMetadataTest#testHwSupportedLevel`; `StaticMetadataTest#testCapabilities`; `ExtendedCameraCharacteristicsTest#testKeys`; `CaptureRequestTest#testAeModeAndLock`, `#testBlackLevelLock`; `BurstCaptureRawTest#testMetadataRoundDown`, `#testManualAutoSwitch` | FULL reports capability 1; required request keys exist (`SENSOR_EXPOSURE_TIME`, `SENSOR_FRAME_DURATION`, `SENSOR_SENSITIVITY`, AE lock, `BLACK_LEVEL_LOCK`, lens keys); required characteristics keys exist; manual exposure and sensitivity are applied and read back; a RAW burst switches between manual and auto without desync | `SENSOR_FRAME_DURATION` is not set directly by the tests; they only assert `frame duration >= exposure time` and pipeline depth. See section 7. |
| F4 | `MANUAL_POST_PROCESSING` capability | `StaticMetadataTest#testCapabilities`; `ExtendedCameraCharacteristicsTest#testKeys`; `CaptureRequestTest#testToneMapControl`, `#testColorCorrectionControl`, `#testLensShadingMap`, `#testAwbModeAndLock`; `CaptureResultTest#testCameraCaptureResultAllKeys` | Required tonemap, colour-correction, lens-shading and AWB-lock request keys exist; tonemap modes include contrast curve and/or gamma+preset; aberration OFF exists; AWB lock works; result keys are present and non-null for a FULL camera (no waivers) | Most checks are gated on `isManualToneMapSupported()` / `isColorCorrectionSupported()`, which are themselves implied by the capability; a camera that advertises the capability but omits a mode still fails the static checks. |
| F5 | Exposure range and max frame duration | `ExtendedCameraCharacteristicsTest#testKeys`; exposure/sensitivity bound checks in `StaticMetadata.java` reached through `CaptureRequestTest#testAeModeAndLock` (`BurstCaptureRawTest` reads the same ranges) | Both `SENSOR_INFO_EXPOSURE_TIME_RANGE` and `SENSOR_INFO_MAX_FRAME_DURATION` are present for FULL + `MANUAL_SENSOR`; clamping helpers enforce min exposure <= 100 us and max exposure >= 100 ms, and sensitivity min/max bounds, when a test uses them | The **value** of `SENSOR_INFO_MAX_FRAME_DURATION` is only fetched (`getMaxFrameDurationChecked`), never asserted. CTS has no numeric max-frame-duration bound. |
| F6 | FULL stream table | `RobustnessTest#testVerifyMandatoryOutputCombinationTables`; `RobustnessTest#testMandatoryOutputCombinations` | The first test checks that every required legacy/limited/burst/FULL/RAW/LEVEL_3 row is present in the framework-generated mandatory combinations for the advertised level and stream sizes; the second opens the camera and creates/captures each advertised non-reprocessable combination | The mandatory list is a **synthetic** framework key generated from level, capabilities and `SCALER_STREAM_CONFIGURATION_MAP` (`CameraCharacteristics.java:3652-3684`), so this checks the HAL's advertised sizes against the tables rather than a vendor list. Both tests are needed: the first catches a missing row, the second proves the session actually works. |
| L1 | `YUV_REPROCESSING` capability | `StaticMetadataTest#testHwSupportedLevel`; `ExtendedCameraCharacteristicsTest#testReprocessingCharacteristics`; `ReprocessCaptureTest` (all 21 tests); `RobustnessTest#testMandatoryReprocessConfigurations`; `PerformanceTest#testReprocessingCaptureStall` | LEVEL_3 reports capability 7; `REQUEST_MAX_NUM_INPUT_STREAMS == 1`; `YUV_420_888` is an input; each input has YUV_420_888/JPEG outputs; every input size is also an output size; ZSL edge/noise-reduction modes are listed; `REPROCESS_MAX_CAPTURE_STALL` is reported and <= 4; YUV->YUV and YUV->JPEG reprocessing works at maximum sizes, in bursts, with timestamps and request keys; mandatory reprocessable combinations can be created and captured | `testStaticBurstCharacteristics` asserts that max JPEG is no larger than max YUV, not that the two are equal. "Does not drop frame rate" is **not** asserted: `PerformanceTest` logs reprocessing latency/throughput and only asserts a stall bound in `testReprocessingCaptureStall`. |
| L2 | `RAW` capability | `StaticMetadataTest#testHwSupportedLevel`; `StaticMetadataTest#validateRawCapability`; `ExtendedCameraCharacteristicsTest#testStaticRawCharacteristics`; `StillCaptureTest#testBasicRawCapture`, `#testFullRawCapture`; `BurstCaptureRawTest` (4 tests); `DngCreatorTest#testSingleImageBasic` | LEVEL_3 reports capability 3; RAW_SENSOR output exists; RAW metadata keys exist (white level, CFA, colour transforms, black level, hot-pixel modes); max RAW size matches the pixel/active array; a RAW buffer is captured; RAW+JPEG+DNG sessions work; RAW bursts work; a DNG generated from the capture passes native DNG validation | `StillCaptureTest#testBasicRawCapture` checks buffer availability and dimensions, not pixel content. DNG optional metadata completeness is not exhaustively checked. The manual decode step in section 6 closes this. |
| L3 | Two extra regular stream combinations | `RobustnessTest#testVerifyMandatoryOutputCombinationTables` (`level3Combinations`, gated by `isHardwareLevelAtLeast(LEVEL_3)` at lines 2803-2810); `RobustnessTest#testMandatoryOutputCombinations` | Exactly the two LEVEL_3 rows (PRIV PREVIEW/PRIV VGA/YUV MAX/RAW MAX and PRIV PREVIEW/PRIV VGA/JPEG MAX/RAW MAX) are present and can be configured/captured | The runtime test iterates the framework-generated list; the static test is what pins the two rows. |
| L4 | Two extra reprocessable stream combinations | `RobustnessTest#testVerifyReprocessMandatoryOutputCombinationTables` (`level3Combinations`, gated at lines 3050-3057); `RobustnessTest#testMandatoryReprocessConfigurations` | LEVEL_3 reprocessable rows with YUV/PRIVATE maximum input plus preview, VGA, RAW maximum and JPEG maximum outputs are present and can be created, fed an input image and captured | CTS checks three LEVEL_3 rows: YUV input with RAW, PRIV input with RAW+JPEG, and YUV input with RAW+JPEG. It does not check the "input maximum is also a YUV output maximum" row from `LEVEL3-REQUIREMENTS.md`; `ReprocessCaptureTest#testBasicYuvToYuvReprocessing` covers that separately. |
| L5 | Truthful reporting | No dedicated test | — | CTS enforces level -> capability/key consistency (`StaticMetadataTest#testHwSupportedLevel`, `#testCapabilities`) and checks that a camera meeting all BURST prerequisites reports the capability, but it does not fail an over-capable camera that reports a **lower** level, and it cannot see camera IDs hidden from the public API. This row stays a manual review. |

### Tests worth running but not primary evidence

- `CameraDeviceTest` – session creation, templates, prepare, abort. Useful regression signal, not a
  LEVEL_3 row.
- `CaptureResultTest#testCameraCaptureResultAllKeys` – broad result-key presence, including the
  FULL no-waiver path.
- `LogicalCameraDeviceTest` – only relevant once a logical multi-camera with physical IDs is
  visible.
- `MultiResolutionReprocessCaptureTest` – UHR sensors only; the A024 sensors are ~12.5 MP and do not
  advertise `ULTRA_HIGH_RESOLUTION_SENSOR`, so this is expected to skip.
- `PerformanceTest#testReprocessingCaptureStall` – the only performance test with a hard assertion
  relevant to reprocessing; the latency/throughput tests only report metrics.

### What CTS does not cover

1. **Hidden camera IDs.** CTS enumerates `CameraManager.getCameraIdList()` and, in addition, hidden
   physical IDs returned by `getPhysicalCameraIds()` (`Camera2AndroidTestCase.java:78,145-180`). On
   the A024, IDs 0 and 1 return an empty physical-ID set, so HAL devices 2, 3 and 4 are invisible to
   CTS. Their LEVEL_3 claim cannot be validated until issue #4 exposes them.
2. **Pixel-level image quality.** CTS checks dimensions, buffer availability, DNG structure and
   basic reprocessing; it does not grade image quality.
3. **All DNG optional metadata.** `DngCreatorTest` validates the generated DNG, but the level's
   "DNG-related optional metadata" promise is not enumerated row by row.
4. **Frame rate while reprocessing.** No CTS assertion that YUV reprocessing leaves the capture rate
   unchanged; only the stall bound in `PerformanceTest`.
5. **Numeric max frame duration.** Presence is checked; the value is not bounded.
6. **Truthful level in the upward direction.** As above, L5 is one-way and needs review.
7. **Vendor metadata keys.** `vendor.*` keys are outside CTS; the probe dump is the source.

## 2. The device baseline this plan runs against

From [`audit/REPORT.md`](../audit/REPORT.md) and
[`audit/2026-12-07-nothing-phone-3-stock.json`](../audit/2026-12-07-nothing-phone-3-stock.json):

| Property | ID 0 (back) | ID 1 (front) |
|---|---|---|
| Reported level | LEVEL_3 (3) | LEVEL_3 (3) |
| Capabilities | BC, RAW, YUV_REPROCESSING, PRIVATE_REPROCESSING, MANUAL_SENSOR, BURST_CAPTURE, MANUAL_POST_PROCESSING, READ_SENSOR_SETTINGS, STREAM_USE_CASE, DYNAMIC_RANGE_TEN_BIT, COLOR_SPACE_PROFILES, CONSTRAINED_HIGH_SPEED_VIDEO | same, without CONSTRAINED_HIGH_SPEED_VIDEO |
| Pixel array | 4096x3072 | 4080x3072 |
| RAW / JPEG / YUV maximum | 4096x3072 | 4080x3072 |
| Reprocessing inputs | PRIVATE(34), YUV(35), YCBCR_P010(54), max 4096x3072 | same, max 4080x3072 |
| `REQUEST_MAX_NUM_INPUT_STREAMS` | 1 | 1 |
| `REPROCESS_MAX_CAPTURE_STALL` | 2 | 2 |
| `SYNC_MAX_LATENCY` | 0 | 0 |
| AE / AWB lock | true / true | true / true |
| `getPhysicalCameraIds()` | empty | empty |
| Hidden HAL devices | 2, 3 (back), 4 (logical multi-camera) – not reachable by apps | — |

This table is the expected input to the run record in section 8. If a later build changes any value,
re-run the probe before running CTS.

## 3. Running CTS

### Module, package and runner

| Item | Value |
|---|---|
| CTS module | `CtsCameraTestCases` (`tests/camera/Android.bp`) |
| Test APK | `android-cts/testcases/CtsCameraTestCases.apk` |
| Package | `android.camera.cts` |
| Runner | `androidx.test.runner.AndroidJUnitRunner` |
| Instrumentation | `android.camera.cts/androidx.test.runner.AndroidJUnitRunner` |
| Reference runtime hint | `12m7s` for the whole module (`tests/camera/AndroidTest.xml`) |
| Module timeout | 600 min |

The harness installs the APK itself, wakes the device and dismisses the keyguard
(`AndroidTest.xml`, `SuiteApkInstaller` + `RunCommandTargetPreparer`).

### Prerequisites

- **CTS host package for Android 17**, matching the device SDK 37. Do not mix a 16 CTS package with
  a 17 device. Download from <https://source.android.com/docs/compatibility/cts/downloads>.
- **Device build:** a `user` build is required for official compatibility results. A `userdebug`
  build is acceptable for local triage, but record that the result is not certifiable.
- **No root and no unlocked bootloader are required** for the camera CTS modules. Do not root the
  device for this plan; use the stock build first.
- **No other camera client.** Close the probe app, the stock camera and any app that can hold the
  camera. Disable camera access restrictions for the test package (the harness grants `CAMERA`).
- Screen unlocked and device awake; the harness handles wake/keyguard, but a PIN-locked device may
  still block some activity-based tests.
- Battery and thermal headroom for the long `RobustnessTest` and `CaptureRequestTest` runs.
- `adb` authorised for the host; `adb shell dumpsys media.camera` must work (it does on the stock
  build; see `audit/REPORT.md`).
- `adb logcat -c` before a run; keep the log for failures.

### Start the CTS console

```bash
# from the directory where the CTS package was unzipped
./android-cts/tools/cts-tradefed
```

Inside the console:

```text
list devices
```

Confirm exactly one `DEVICE` with the expected serial and state `Available`.

### Targeted commands

Run a single class with `-t`. The documented Tradefed form is
`<package>.<Class>` or `<package>.<Class>#<method>`.

```text
run cts -m CtsCameraTestCases -s <serial> \
  -t android.hardware.camera2.cts.StaticMetadataTest
```

Repeat `-t` for each class in a tier. If the Tradefed build in use accepts only one `-t` per
invocation, run one invocation per filter and aggregate the sessions.

**Tier 0 – metadata and key presence (fast, no capture):**

```text
run cts -m CtsCameraTestCases -s <serial> \
  -t android.hardware.camera2.cts.StaticMetadataTest \
  -t android.hardware.camera2.cts.ExtendedCameraCharacteristicsTest \
  -t android.hardware.camera2.cts.CaptureResultTest
```

**Tier 1 – stream tables and reprocessing metadata:**

```text
run cts -m CtsCameraTestCases -s <serial> \
  -t android.hardware.camera2.cts.RobustnessTest#testVerifyMandatoryOutputCombinationTables \
  -t android.hardware.camera2.cts.RobustnessTest#testVerifyReprocessMandatoryOutputCombinationTables
```

**Tier 2 – behavioural session and capture tests (the real gate):**

```text
run cts -m CtsCameraTestCases -s <serial> \
  -t android.hardware.camera2.cts.RobustnessTest#testMandatoryOutputCombinations \
  -t android.hardware.camera2.cts.RobustnessTest#testMandatoryReprocessConfigurations \
  -t android.hardware.camera2.cts.ReprocessCaptureTest \
  -t android.hardware.camera2.cts.BurstCaptureTest \
  -t android.hardware.camera2.cts.BurstCaptureRawTest \
  -t android.hardware.camera2.cts.StillCaptureTest \
  -t android.hardware.camera2.cts.CaptureRequestTest \
  -t android.hardware.camera2.cts.DngCreatorTest
```

**Full module – final evidence before any override is merged:**

```text
run cts -m CtsCameraTestCases -s <serial> --abi arm64-v8a --shards 1
```

`--abi arm64-v8a` avoids a redundant 32-bit pass for the Java tests. For an official CTS result,
drop the `--abi` filter and let CTS run its default ABI parametrisation.

### Running one camera ID at a time

The test base reads an instrumentation argument named `camera-id`
(`Camera2AndroidTestRule.java:94-98,218-223`); when set to a visible ID, only that ID is tested.
This is useful to attribute a failure to the back or front camera.

Through the harness, pass it as a module instrumentation argument. The map-option spelling differs
between Tradefed versions; check `run cts --help` for the exact form, then use:

```text
run cts -m CtsCameraTestCases -s <serial> \
  --module-arg CtsCameraTestCases:instrumentation-arg:camera-id=0 \
  -t android.hardware.camera2.cts.RobustnessTest#testMandatoryOutputCombinations
```

For quick triage only, install the CTS APK and call the runner directly:

```bash
adb install -g -r -t android-cts/testcases/CtsCameraTestCases.apk
adb shell am instrument -w -r \
  -e class android.hardware.camera2.cts.StaticMetadataTest \
  -e camera-id 0 \
  android.camera.cts/androidx.test.runner.AndroidJUnitRunner
```

Direct `am instrument` does not reproduce the harness options (`hidden-api-checks=false`,
APK cleanup, device listeners). Use it to debug, not as the recorded result.

### atest (only inside an AOSP tree)

`atest` can run the same module when an Android 17 source tree is checked out and built:

```bash
ANDROID_SERIAL=<serial> \
  atest CtsCameraTestCases:android.hardware.camera2.cts.StaticMetadataTest
```

Method filter:

```bash
ANDROID_SERIAL=<serial> \
  atest CtsCameraTestCases:android.hardware.camera2.cts.RobustnessTest#testVerifyMandatoryOutputCombinationTables
```

Pass Tradefed options after `--`. For a stock device that is not connected to an AOSP build, use the
CTS Tradefed package above; `atest` is not the supported path for a prebuilt CTS run.

### Runtime expectations

The CTS config's own `runtime-hint` is **12m7s** for the whole module on the reference device. Treat
that as a lower bound, not a promise for the A024. Budget:

| Run | Estimated wall clock | Notes |
|---|---|---|
| Tier 0 | 3–10 min | metadata only, but `ExtendedCameraCharacteristicsTest` opens a few sessions |
| Tier 1 | 5–15 min | framework-generated combination checks; no long captures |
| Tier 2 | 20–45 min | 100-frame YUV bursts, full reprocessing matrix, manual exposure sweep |
| Full module | 30–90 min | first run includes install and possible retries; both cameras |

These are estimates. Record the actual duration from the result XML; after the first run, replace the
estimates with measured numbers.

### Getting the results

Inside the console:

```text
list results
```

Then read the session directory on the host:

```text
android-cts/results/<session_id>/
  test_result.xml      # machine-readable, per test case and per module
  result.html          # human-readable summary
  logs/                # device logcat and host logs
```

For a failed test, open `test_result.xml`, find the `<Test>` entry, and read the stack trace and the
`logcat` attachment. A test that is reported as `skipped`, `ASSUMPTION_FAILURE` or `NOT_EXECUTED`
does **not** count as evidence for the corresponding row.

Retry only the failures:

```text
run retry --retry <session_id>
```

Keep the original session; do not overwrite it with a retry.

## 4. Manual behavioural checklist

CTS covers the table rows above, but not the gaps in section 1. Complete this checklist for each
visible camera ID, and attach the files named in section 8. The probe app belongs to this repository
and is metadata-only; use it for the reported state, and a third-party capture app for output.

Tools:

- **Probe app** (`com.namvunhatle.camera2probe`, this repo): dumps the level, capabilities, keys,
  output/input formats and physical IDs per camera ID. Baseline:
  `audit/2026-12-07-nothing-phone-3-stock.json`.
- **Open Camera** (`net.sourceforge.opencamera`, GPL): Camera2 API, RAW/DNG, burst. Verify the
  installed package with `adb shell pm list packages | grep -i opencamera`.
- **Camera2 API Probe** (Airbeat): a second, independent display of level/capabilities/stream map.
  Verify the package name on the installed build before recording it; do not assume it.
- Host-side DNG checks: `exiftool`, `dcraw -i -v`, `dnglab validate`, or `rawpy`/`libraw`.

### 4.1 Setup

```bash
adb shell getprop ro.build.fingerprint
adb shell getprop ro.build.type
adb shell dumpsys media.camera > before-media-camera.txt
adb logcat -c
adb install -r app/build/outputs/apk/debug/app-debug.apk
adb shell am start -n com.namvunhatle.camera2probe/.MainActivity
adb pull /sdcard/Download/camera2-<device>-<timestamp>.json
```

Record: build fingerprint, build type, serial (redact in the public report), CTS package version,
probe JSON, date.

### 4.2 RAW output

For each visible ID:

1. Open Camera → Settings → enable Camera2 API and RAW (DNG); select the back/front camera.
2. Capture at the largest still size, in good light.
3. Confirm that a `.dng` file exists and is not zero-length.
4. Check the DNG with `exiftool` and a decoder:
   - `ImageWidth`/`ImageHeight` equal the metadata maximum (ID 0: 4096x3072; ID 1: 4080x3072)
     and are not silently upscaled from a smaller buffer;
   - `CFAPattern`, `BitsPerSample`, `BlackLevel`, `WhiteLevel`, `AsShotNeutral`/`AsShotWhiteXY`
     and `DNGVersion` are present and plausible;
   - `dcraw -i -v` or `dnglab validate` reads the file, and a rendered preview is non-uniform
     (not a black, green or noise-only frame).
5. Repeat with RAW+JPEG. Confirm both outputs have matching dimensions and timestamps.

CTS cross-checks: `StillCaptureTest#testBasicRawCapture`, `#testFullRawCapture`,
`DngCreatorTest#testSingleImageBasic`, `BurstCaptureRawTest#testRawSensorSize`.

To make CTS write its validated DNG to the device for inspection:

```bash
adb shell setprop log.tag.DngCreatorTest VERBOSE
# run DngCreatorTest, then pull:
adb shell ls /sdcard/Android/data/android.camera.cts/files/
adb pull /sdcard/Android/data/android.camera.cts/files/camera_basic_0_raw16.dng
adb shell setprop log.tag.DngCreatorTest INFO
```

### 4.3 YUV reprocessing and ZSL

Reprocessing is not exposed by the stock camera UI and is not reliably exposed by third-party
camera UIs. The authoritative check is CTS:

- `ReprocessCaptureTest#testBasicYuvToYuvReprocessing`
- `ReprocessCaptureTest#testBasicYuvToJpegReprocessing`
- `ReprocessCaptureTest#testReprocessingSizeFormat` and `#testReprocessingSizeFormatWithPreview`
- `ReprocessCaptureTest#testBurstReprocessing`
- `ReprocessCaptureTest#testReprocessTimestamps`, `#testReprocessJpegExif`,
  `#testReprocessRequestKeys`
- `RobustnessTest#testMandatoryReprocessConfigurations`

For each of these, record the result and attach a `test_result.xml` excerpt. If any fails, treat L1
or L4 as not delivered even when the metadata still says LEVEL_3.

Manual ZSL check (this exercises the app-facing ZSL path, not YUV reprocessing):

1. In Open Camera, enable the Camera2 API and the ZSL/fast-burst option if the build exposes it.
2. Capture a moving subject; repeat at the largest JPEG size.
3. Confirm the shutter responds without the usual still-capture freeze, the frame count matches the
   requested burst, and there are no repeated or dropped frames.
4. Cross-check with `StillCaptureTest#testTakePictureZsl`, `#testBasicRawZslCapture`,
   `#testFullRawZSLCapture` and `ReprocessCaptureTest#testBurstReprocessing`.

If a third-party app cannot show which path it used, do not claim ZSL from it; use the CTS result.
A future capture-capable probe could expose `CONTROL_ENABLE_ZSL` and reprocessing directly (out of
scope for issue #5, which is documentation only).

### 4.4 Burst

1. Open Camera → burst mode; capture at least 20 frames on each visible ID.
2. Confirm the file count, that every file decodes, and that no frame is a duplicate of its
   neighbour (unless the scene is static).
3. With AE/AWB lock available (both IDs report `true`), compare EXIF exposure time and ISO across
   the burst; locked bursts should be stable. Unlocked bursts should vary smoothly, not jump.
4. Watch logcat for `CAMERA_ERROR`, `onCaptureFailed`, buffer-starved or frame-drop messages:

   ```bash
   adb logcat -v time | grep -Ei "Camera|CAMERA_ERROR|CaptureFailed|buffer"
   ```

CTS cross-checks: `BurstCaptureTest#testYuvBurst` (100 frames), `#testJpegBurst` (10 frames),
`BurstCaptureRawTest` (RAW bursts, FULL gated).

### 4.5 Output truth, not just metadata

For every output type, verify the bytes:

- JPEG: decode with `ffmpeg`/`exiftool`/an image viewer; dimensions and orientation match the
  request; no truncation.
- YUV: `ImageReader` output dimensions and row stride match the configured size; CTS does this.
- RAW: section 4.2.
- DNG: section 4.2.

A metadata-only pass (the probe JSON) proves **reported**, not **delivered**. The report must keep
the two columns separate.

### 4.6 Hidden physical IDs (2, 3, 4)

These are not visible to third-party apps and therefore not testable by this plan on the stock
build. Do not mark them pass. Two paths:

1. **Expose them first (issue #4).** If `getPhysicalCameraIds()` starts returning them, CTS
   automatically adds hidden physical IDs to its metadata tests
   (`Camera2AndroidTestCase.java:78,167-180`) and `RobustnessTest` exercises their mandatory stream
   combinations through the logical camera (lines 255-305).
2. **Vendor/allowlisted client.** A client on `vendor.camera.aux.packagelist` may see them, but its
   output is not CTS evidence for a third-party app. Record it as vendor evidence, not as an
   app-visible pass.

HAL device 4 is the logical multi-camera. If it becomes visible, add
`LogicalCameraDeviceTest` and the physical-camera branch of `RobustnessTest` to the run.

## 5. Mapping summary

| FULL baseline | Covered by | LEVEL_3 addition | Covered by |
|---|---|---|---|
| F1 BURST_CAPTURE | `StaticMetadataTest`, `ExtendedCameraCharacteristicsTest#testStaticBurstCharacteristics`, `BurstCaptureTest`, `BurstCaptureRawTest` | L1 YUV_REPROCESSING | `StaticMetadataTest`, `ExtendedCameraCharacteristicsTest#testReprocessingCharacteristics`, `ReprocessCaptureTest`, `RobustnessTest` reprocess tests |
| F2 per-frame control | `StaticMetadataTest#testHwSupportedLevel`, `CaptureRequestTest#testAeModeAndLock` | L2 RAW | `StaticMetadataTest#validateRawCapability`, `ExtendedCameraCharacteristicsTest#testStaticRawCharacteristics`, `StillCaptureTest` RAW tests, `BurstCaptureRawTest`, `DngCreatorTest` |
| F3 MANUAL_SENSOR | `StaticMetadataTest#testCapabilities`, `ExtendedCameraCharacteristicsTest#testKeys`, `CaptureRequestTest` | L3 regular stream table | `RobustnessTest#testVerifyMandatoryOutputCombinationTables` + `#testMandatoryOutputCombinations` |
| F4 MANUAL_POST_PROCESSING | `StaticMetadataTest#testCapabilities`, `CaptureRequestTest` tonemap/colour/shading tests, `CaptureResultTest` | L4 reprocessable stream table | `RobustnessTest#testVerifyReprocessMandatoryOutputCombinationTables` + `#testMandatoryReprocessConfigurations` |
| F5 exposure/max frame duration | `ExtendedCameraCharacteristicsTest#testKeys`, `StaticMetadata` clamping helpers, manual checks | L5 truthful reporting | manual review; no dedicated test |
| F6 FULL stream table | `RobustnessTest` mandatory table + runtime tests | — | — |

## 6. Decision rule: reported vs delivered

Define **delivered level** as the highest level in `LEGACY < LIMITED < FULL < LEVEL_3` whose entire
guarantee set passes, using the requirement rows:

- **LEVEL_3 delivered** only if F1–F6 and L1–L4 all pass, with the relevant CTS tests executed (not
  skipped) and the manual output checks passing.
- If a LEVEL_3-only row fails (usually L1 or L2), the ceiling is **FULL**, provided F1–F6 pass.
- If a FULL row fails, the ceiling is **LIMITED**; if the LIMITED checks fail, **LEGACY**.
- A row with no executed test and no manual evidence is **unknown**, not pass. Unknown on a
  LEVEL_3-only row means LEVEL_3 is not yet proven.

For hidden IDs 2–4, the delivered level is **not measurable via the public API** while they remain
hidden. That is a separate verdict from "fails".

## 7. Known limitations of this validation plan

- CTS is a compatibility floor, not a proof of every sentence in the level javadoc. The gaps are
  listed in section 1 and are why the manual checklist exists.
- The `SENSOR_INFO_MAX_FRAME_DURATION` value and the "YUV reprocessing does not reduce frame rate"
  promise have no hard CTS assertion today.
- CTS cannot see camera IDs that are absent from both `getCameraIdList()` and
  `getPhysicalCameraIds()`.
- `PerformanceTest` metrics are informational; only `testReprocessingCaptureStall` has a threshold
  assertion relevant here.
- A `userdebug` run can prove behaviour locally but is not a certifiable CTS result; record the build
  type.
- The probe app is metadata-only. Until a capture-capable probe exists, reprocessing evidence comes
  from CTS, and RAW/ZSL/burst evidence comes from a third-party app plus host-side file checks.

## 8. Result report template

Copy this block into the PR or the issue comment, one block per camera ID. Keep evidence files in a
directory named `validation/<date>/<camera-id>/` when the run is recorded outside this repository;
do not commit large images or device logs with personal data.

```markdown
## Validation run — <date>

- Device: Nothing A024 (Metroid), <build fingerprint>
- Build type: user | userdebug
- CTS package: android-cts-17.0_r1 (or exact)
- CTS session: <session_id>
- Result XML: <path or attachment>
- Probe dump: <path>
- Serial: <redacted>

### Camera <id> (<back|front>)

- Reported level: LEVEL_3
- Delivered level: LEVEL_3 | FULL | LIMITED | LEGACY | unknown
- Reason for any downgrade: <row and failure>

| Row | Test(s) executed | Pass/Fail/Skip | Evidence |
|---|---|---|---|
| F1 | StaticMetadataTest, Extended#testStaticBurstCharacteristics, BurstCaptureTest | | |
| F2 | StaticMetadataTest#testHwSupportedLevel, CaptureRequestTest#testAeModeAndLock | | |
| F3 | StaticMetadataTest#testCapabilities, CaptureRequestTest | | |
| F4 | StaticMetadataTest#testCapabilities, CaptureRequestTest, CaptureResultTest | | |
| F5 | ExtendedCameraCharacteristicsTest#testKeys, manual bounds | | |
| F6 | RobustnessTest table + runtime | | |
| L1 | Extended#testReprocessingCharacteristics, ReprocessCaptureTest, RobustnessTest reprocess | | |
| L2 | StaticMetadataTest#validateRawCapability, StillCaptureTest RAW, BurstCaptureRawTest, DngCreatorTest | | |
| L3 | RobustnessTest level-3 regular rows | | |
| L4 | RobustnessTest level-3 reprocess rows | | |
| L5 | manual review | | |

### Manual checks

- RAW/DNG: file, dimensions, exiftool summary, decoder result
- YUV reprocessing / ZSL: CTS evidence or explicit "not exposed by third-party app"
- Burst: frame count, decode result, EXIF stability, logcat clean
- Output truth: dimensions and byte-level checks

### Attachments

- [ ] test_result.xml (or the relevant excerpts)
- [ ] probe JSON
- [ ] DNG/JPEG sample and exiftool/decoder output
- [ ] filtered logcat for the failing test
```

## 9. Sources

Repo sources:

- `audit/REPORT.md`, `audit/2026-12-07-nothing-phone-3-stock.json`
- `docs/LEVEL3-REQUIREMENTS.md`

AOSP CTS, tag `android-17.0.0_r1` (all paths under
`https://android.googlesource.com/platform/cts/+/refs/tags/android-17.0.0_r1/`):

- Camera test tree (no `Camera2Level3Test`):
  `tests/camera/src/android/hardware/camera2/cts/`
- `tests/camera/Android.bp` (module `CtsCameraTestCases`, suite `cts`)
- `tests/camera/AndroidManifest.xml` (package `android.camera.cts`, runner)
- `tests/camera/AndroidTest.xml` (runtime hint, install, wake/keyguard)
- `tests/camera/src/android/hardware/camera2/cts/StaticMetadataTest.java` (level and capability
  checks, lines 83-132; RAW capability, lines 529-580)
- `tests/camera/src/android/hardware/camera2/cts/ExtendedCameraCharacteristicsTest.java`
  (`testStaticBurstCharacteristics` line 1445, `testReprocessingCharacteristics` line 1615,
  `testKeys` sensor-range keys lines 1216-1222)
- `tests/camera/src/android/hardware/camera2/cts/BurstCaptureTest.java`
- `tests/camera/src/android/hardware/camera2/cts/BurstCaptureRawTest.java` (FULL gate lines 461-465)
- `tests/camera/src/android/hardware/camera2/cts/ReprocessCaptureTest.java`
- `tests/camera/src/android/hardware/camera2/cts/StillCaptureTest.java` (RAW tests lines 393-520)
- `tests/camera/src/android/hardware/camera2/cts/CaptureRequestTest.java`
  (`testAeModeAndLock` line 484, manual sweep line 2468-2533)
- `tests/camera/src/android/hardware/camera2/cts/CaptureResultTest.java`
- `tests/camera/src/android/hardware/camera2/cts/DngCreatorTest.java`
- `tests/camera/src/android/hardware/camera2/cts/PerformanceTest.java`
  (`testReprocessingCaptureStall` line 895)
- `tests/camera/src/android/hardware/camera2/cts/RobustnessTest.java`
  (`testMandatoryOutputCombinations` line 221, `testMandatoryReprocessConfigurations` line 865,
  `testVerifyMandatoryOutputCombinationTables` line 2495, level-3 gate lines 2803-2810,
  `testVerifyReprocessMandatoryOutputCombinationTables` line 2928, level-3 gate lines 3050-3057)
- `tests/camera/src/android/hardware/camera2/cts/testcases/Camera2AndroidTestCase.java` (hidden
  physical IDs, lines 78 and 145-180)
- `tests/camera/src/android/hardware/camera2/cts/testcases/Camera2AndroidTestRule.java`
  (`camera-id` override, lines 94-98 and 218-223)
- `tests/camera/utils/src/android/hardware/camera2/cts/helpers/StaticMetadata.java`
  (per-frame control line 322, exposure bounds lines 67-68 and 414-432)

Framework:

- `core/java/android/hardware/camera2/CameraCharacteristics.java`, tag `android-17.0.0_r1`
  (synthetic mandatory stream combinations, lines 3652-3684)
- `core/java/android/hardware/camera2/CameraMetadata.java` (level and capability constants)
- API reference: `CameraDevice` guaranteed configurations,
  <https://developer.android.com/reference/android/hardware/camera2/CameraDevice>
- Android 17 CDD, section 7.5.4,
  <https://source.android.com/docs/compatibility/17/android-17-cdd>

Tooling:

- CTS downloads, <https://source.android.com/docs/compatibility/cts/downloads>
- Running CTS, <https://source.android.com/docs/compatibility/cts/run>
- `atest`, <https://source.android.com/docs/core/tests/development/atest>

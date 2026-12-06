# metroid-camera2api-support

Research and tooling toward full Camera2 API **level 3** support on **every physical
camera ID** of an Android device.

> **Status: research.** Nothing is enabled yet. The first deliverable is an audit: what each
> camera ID reports today, what LEVEL_3 actually requires, and which gaps are metadata, vendor
> HAL configuration, or hardware that cannot meet the requirement.

## Status

| Area | State |
|---|---|
| LEVEL_3 requirement matrix (CDD + Camera2 CTS) | first version in [docs/LEVEL3-REQUIREMENTS.md](docs/LEVEL3-REQUIREMENTS.md) |
| Probe app: every camera ID and physical ID to JSON | implemented in `app/`; built by `scripts/ci.sh` |
| Target device | Nothing Phone (3), SM8735, Nothing OS 5.0 (Android 17 / API 37), rooted |
| On-device audit | stock baseline in [audit/REPORT.md](audit/REPORT.md): 5 HAL cameras, all LEVEL_3; apps see 2, aux cameras hidden |
| Override path (vendor metadata, device tree, module) | `vendor.camera.aux.packagelist` is the likely gate; needs root to test |
| Host-side analyzer (F1-F6, L1-L4) | `tools/analyze.py` reads a probe dump and prints pass/fail/unknown per camera ID; tests in `tools/tests/` |
| Validation (CTS camera classes, third-party probes) | not started |
| Tests | `scripts/ci.sh` runs the analyzer unit tests and one analysis on every push and pull request |

## Goal

Make the camera stack report `INFO_SUPPORTED_HARDWARE_LEVEL_3` for every camera ID — including
the physical cameras behind a logical multi-camera — and actually back that claim. Spoofing the
flag alone is out of scope: apps that check the level will then use features the HAL does not
deliver, and the result is worse than an honest LIMITED or FULL.

## Approach (provisional)

1. Encode the LEVEL_3 requirements as a checklist from the Android CDD, the framework source
   and the API reference. The public API docs only summarise the level (FULL plus YUV
   reprocessing, RAW capture and additional stream configurations); the exact capabilities and
   stream tables live in the framework javadoc and the `CameraDevice` reference. Modern CTS has
   no single `Camera2Level3Test` class; the guarantees are spread across several camera tests.
2. Dump every camera ID's static characteristics, `CameraManager.getPhysicalCameraIds()`,
   openable formats and `dumpsys media.camera` output from a real device.
3. Diff the dump against the checklist. Classify every gap as metadata-only, vendor HAL
   configuration, or a hardware limit.
4. Pick the narrowest fix that makes the reported level true for that device, then validate
   with CTS and with apps that actually exercise the capabilities.

## Open questions

- Which device family is the first target? Vendor HAL (Qualcomm CamX, MediaTek, Samsung) decides
  which overrides are even possible.
- Is the bootloader unlocked and is root available? Several paths need a writable vendor image.
- Do the physical camera IDs appear in `CameraManager.getCameraIdList()`, or only behind the
  logical camera? Many vendors hide the aux sensors from third-party apps.
- Does the audit tool ship as an Android app, as `adb` + host-side scripts, or both?

## Install

Build requirements: JDK 17 and an Android SDK with platform 35.

```bash
./gradlew :app:assembleDebug
```

The APK is `app/build/outputs/apk/debug/app-debug.apk`. Experimental `0.x` builds are
debug-signed; there is no release key yet.

## Usage

```bash
adb install -r app/build/outputs/apk/debug/app-debug.apk
adb shell am start -n com.namvunhatle.camera2probe/.MainActivity
adb pull /sdcard/Download/camera2-<device>-<timestamp>.json
```

Analyze a dump (default: the committed stock audit) with the standard-library host tool:

```bash
python3 tools/analyze.py [dump.json]        # table per camera ID
python3 tools/analyze.py --json dump.json   # machine-readable
python3 tools/analyze.py --help
```

The analyzer exits `1` when at least one requirement is contradicted and `0` when every row is
`pass` or `unknown`; `unknown` means the dump lacks the key or the physical ID is not accessible.


The app reads metadata only. It requests only `CAMERA`, for the characteristics keys that are
permission-gated; it never opens a camera and sends nothing over the network. The dump covers
every ID in `CameraManager.getCameraIdList()`, the physical IDs behind each logical camera, all
`CameraCharacteristics` keys by name, and the output, input and reprocessing formats from
`StreamConfigurationMap`.

## Limitations

- The probe app compiles against API 35 with AGP 8.7 (the pinned toolchain); it runs on
  Android 17 and only uses Camera2 APIs available since API 29.
- LEVEL_3 is declared by the vendor camera HAL. Editing metadata can change what the framework
  reports without changing what the hardware does.
- LEVEL_3 requires RAW capture, which most sensors other than the main camera do not provide;
  some physical IDs may only ever reach FULL.
- Physical cameras behind a logical multi-camera are not always openable by third-party apps;
  some of the required guarantees are per logical device, not per physical ID.

## Contributing

See [CONTRIBUTING.md](CONTRIBUTING.md). Issues and labels are described there too.

## Credits & upstream licenses

- Repository scaffolded from [namvunhatle/project-template](https://github.com/namvunhatle/project-template)
  (CI, release, labels and issue forms).
- No third-party code is vendored yet. Record upstream project, link and license here when it is.

## License

Not chosen yet: see `LICENSE.TODO`.

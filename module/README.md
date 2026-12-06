# Camera Aux Unlock

Zygisk module for KernelSU + ZygiskNext. It makes every app see the hidden Camera2 cameras on
Nothing OS: ID 2 (ultrawide), 3 (tele) and 4 (logical multi-camera).

## Why this works

Nothing OS hides camera IDs >= 2 in framework Java
(`CameraManager$CameraManagerGlobal.onStatusChangedLocked`): it compares
`ActivityThread.currentOpPackageName()` with `vendor.camera.aux.packagelist` and drops every ID
>= 2 when the caller is not listed. The camera service already exposes all five devices; only the
client-side list is filtered.

On Android 17 the framework reads the property with `__system_property_find()` +
`__system_property_read_callback()`. This module hooks that callback inside
`libandroid_runtime.so`, only for `vendor.camera.aux.packagelist`, and reports the current process
package name. No per-app configuration, no system file changes.

## Requirements

- KernelSU (>= 10940) with KernelSU Manager (ksud >= 11575)
- ZygiskNext installed and enabled
- Device: Nothing Phone (3) A024, Nothing OS 5.0 / Android 17 (API 37), arm64
- The module ships `arm64-v8a` and `armeabi-v7a`

## Build

Built in GitHub Actions only (`.github/workflows/module.yml`); the NDK is provisioned on the
runner. Do not build locally.

The workflow produces `camera-aux-unlock.zip` with:

```
module.prop
zygisk/arm64-v8a.so
zygisk/armeabi-v7a.so
README.md
```

## Install

1. Download the `camera-aux-unlock` artifact from the workflow run.
2. KernelSU Manager -> Modules -> Install from storage -> `camera-aux-unlock.zip`.
3. Reboot.
4. Open the Camera2 Probe app: `getCameraIdList()` should now list `0, 1, 2, 3, 4`.

There is no `system/` overlay and no metamodule is required: the module is systemless by
construction (it lives in `/data/adb/modules/camera-aux-unlock` and only loads a Zygisk library).

## Disable

Create an empty file at `/data/adb/modules/camera-aux-unlock/disabled` (root shell or KernelSU
Manager's file browser), then force-stop target apps or reboot. Delete the file to re-enable.

## Notes and risks

- All apps with CAMERA permission will see the extra cameras; some may pick a lens they do not
  expect.
- The stock camera is unaffected: it is already in the vendor allowlist.
- CTS is not guaranteed; validate with the Camera2 Probe and the plan in `docs/VALIDATION.md` of
  the main repository.
- Zygisk modules load per process; after changing the toggle, force-stop apps (or reboot).

## License

Module code: MIT (see `LICENSE`). The vendored Zygisk API header (`include/zygisk.hpp`) is
copyright John "topjohnwu" Wu and carries its own permissive license at the top of the file.

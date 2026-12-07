# Camera Aux Unlock

Zygisk module for KernelSU + ZygiskNext (and other Zygisk implementations). It makes every app
see the hidden Camera2 cameras on Nothing OS: ID 2 (ultrawide), 3 (tele) and 4 (logical
multi-camera), and it moves the logical multi-camera to the front of the back-camera list so apps
that simply take the first camera use the multi-camera instead of the standalone ID 0.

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

Both the property hook and the camera-reorder hook are installed from
`postAppSpecialize`, after the process has been specialized as an app. `onLoad` installs
nothing, and `preServerSpecialize`/`postServerSpecialize` are no-ops, so system_server and
zygote are never hooked. The module directory fd returned by Zygisk is closed after the
`hook.dex` and `hook/<abi>.so` files have been loaded.

With the complete list visible, `getCameraIdList()` still starts with the standalone back camera
(ID "0"). Apps such as Instagram take the first back camera, so they never see the physical IDs of
the multi-camera. The module therefore installs a second hook with [LSPlant](https://github.com/LSPosed/LSPlant)
on `android.hardware.camera2.CameraManager.getCameraIdList()`:

1. the callback calls the original method through LSPlant's backup `Method`;
2. it asks `CameraManager.getPhysicalCameraIds(id)` for each returned id;
3. the first id whose physical set has more than one entry is moved to index 0;
4. every other id is kept, in its original order.

Ids are never remapped or hidden, and the list is returned unchanged when no logical
multi-camera is found. The hook is idempotent: a list that already starts with the logical camera
is returned as is. A `reordered camera list: ...` line is written to logcat once per process.

### ART hook build

The Java ART hook cannot live in the Zygisk entry library directly: LSPlant needs a C++23
toolchain with libc++ modules, plus ShadowHook and xDL. CI builds a self-contained
`hook/<abi>.so` from pinned sources:

- LSPlant (LGPL-3.0) for the Java hook,
- ShadowHook (MIT) as the inline-hook backend,
- xDL (MIT) for `libart.so` symbol lookup.

The Zygisk library reads `hook/<abi>.so` and `hook.dex` from the module directory in
`preAppSpecialize`, loads the `.so` from a memfd with `android_dlopen_ext`, and installs the hook
in `postAppSpecialize` after loading the small callback dex with `InMemoryDexClassLoader`. If
LSPlant cannot initialise on the running Android build, the module logs the error and leaves the
camera list untouched instead of crashing the process.

ShadowHook is built with a small pinned patch that skips its optional DL-init/fini monitor.
ShadowHook otherwise hooks linker64's `soinfo::call_constructors()/call_destructors()` during
`shadowhook_init()`; ReZygisk on Android 17 already modifies the linker, so that step fails with
error 12 and takes the whole init down. The module does not use the DL-init/fini callbacks:
LSPlant only calls `shadowhook_hook_func_addr()` on already-loaded `libart.so` addresses, which
does not use the monitor. The patch removes only the failing init step; see
`third_party/NOTICE.md` and `hook/patches/`.

Expected logcat sequence when the hook is active (app process):

```
CameraAuxUnlock: onLoad: process=<app> (no hooks installed)
CameraAuxUnlock: preAppSpecialize: nice_name=<app> uid=<uid> enabled=1
CameraAuxUnlock: closed module dir fd <fd>
CameraAuxUnlock: postAppSpecialize: nice_name=<app> activity=... cmdline=... uid=<uid>
CameraAuxUnlock: postAppSpecialize: app package=<app>
CameraAuxUnlock: property hook installed, package=<app>
CameraAuxUnlock: shadowhook version ... init(mode=SHARED, debuggable=false): errno=0 (OK)
CameraAuxUnlock: shadowhook init ok (linker DL monitor disabled by build)
CameraAuxUnlock: lsplant initialised
CameraAuxUnlock: getCameraIdList hook installed
CameraAuxUnlock: camera reorder hook active
CameraAuxUnlock: reordered camera list: 4,0,1,2,3
```

system_server must only show `onLoad: process=system_server (no hooks installed)`,
`preServerSpecialize: system_server (no hooks)` and
`postServerSpecialize: system_server (no hooks)`; no `property hook installed`, no
`getCameraIdList hook installed`.

## Requirements

- KernelSU (>= 10940) with KernelSU Manager (ksud >= 11575)
- ZygiskNext (or another Zygisk implementation) installed and enabled
- Device: Nothing Phone (3) A024, Nothing OS 5.0 / Android 17 (API 37), arm64
- The module ships `arm64-v8a` and `armeabi-v7a`

## Build

Built in GitHub Actions only (`.github/workflows/module.yml`); the NDK, CMake and all pinned
third-party sources are provisioned on the runner. Do not build locally.

The workflow produces `camera-aux-unlock.zip` with:

```
module.prop
zygisk/arm64-v8a.so
zygisk/armeabi-v7a.so
hook/arm64-v8a.so
hook/armeabi-v7a.so
hook.dex
licenses/
README.md
```

## Install

1. Download the `camera-aux-unlock` artifact from the workflow run.
2. KernelSU Manager -> Modules -> Install from storage -> `camera-aux-unlock.zip`.
3. Reboot.
4. Open the Camera2 Probe app: `getCameraIdList()` should contain `0, 1, 2, 3, 4`; with the ART
   hook active the order starts with the logical multi-camera (`4, 0, 1, 2, 3`). No id is removed.
5. Open Instagram's in-app camera and check logcat for `reordered camera list:`.

There is no `system/` overlay and no metamodule is required: the module is systemless by
construction (it lives in `/data/adb/modules/camera-aux-unlock` and only loads shared libraries).

## Disable

Create an empty file at `/data/adb/modules/camera-aux-unlock/disabled` (root shell or KernelSU
Manager's file browser), then force-stop target apps or reboot. Delete the file to re-enable.

## Notes and risks

- All apps with CAMERA permission will see the extra cameras, and the first back camera will now
  be the logical multi-camera. Apps that hardcode an expected id order may behave differently.
- `getCameraIdList()` can be inlined by AOT/JIT into a caller; in that case the LSPlant hook may
  not fire for that caller. LSPlant's deoptimization is per caller and is not attempted here.
- LSPlant is a runtime hook; an unsupported ART build logs an error and disables the reorder, but
  the property hook still exposes the cameras.
- The stock camera is unaffected: it is already in the vendor allowlist.
- CTS is not guaranteed; validate with the Camera2 Probe and the plan in `docs/VALIDATION.md` of
  the main repository.
- Zygisk modules load per process; after changing the toggle, force-stop apps (or reboot).

## Licenses

Module code: MIT (see `LICENSE`). The vendored Zygisk API header (`include/zygisk.hpp`) is
copyright John "topjohnwu" Wu and carries its own permissive license at the top of the file.
Third-party ART components and their licenses are listed in `third_party/NOTICE.md` (shipped as
`NOTICE.md`) and under `licenses/` in the module zip. LSPlant and DexBuilder are LGPL-3.0; their sources are
fetched at the pinned commits by the build script, and the bridge can be relinked from this
repository.

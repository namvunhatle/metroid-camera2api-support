# Third-party components

The ART bridge (`hook/<abi>.so`, built from `module/hook/`) statically links the
following projects. They are fetched by `.github/scripts/build-lsplant.sh` at
pinned commits; the license texts are in `licenses/`.

| Project | Version / commit | License | Use |
| --- | --- | --- | --- |
| [LSPlant](https://github.com/LSPosed/LSPlant) | `afa900775f9d3a39970b0d6b7c7d4202ded61042` | LGPL-3.0 | Java ART method hook (`lsplant::Init` / `lsplant::Hook`) |
| [DexBuilder](https://github.com/LSPosed/DexBuilder) | `ac7fb2230954ee311808bad469b0db501f31bfb8` (LSPlant submodule) | LGPL-3.0 (LICENSE file; some source headers still say AGPL from before the 2022 license switch) | Runtime stub dex generation inside LSPlant |
| [ShadowHook](https://github.com/bytedance/android-inline-hook) | `5a3721710b088435369fd79a2bb8f5b32df82dcd` | MIT | Inline hook backend passed to LSPlant |
| [xDL](https://github.com/hexhacking/xDL) | `1e0b6254165a2ddcbd32f77a371700c69155acf8` (LSPlant test submodule) | MIT | `libart.so` symbol lookup (`.dynsym`, `.symtab`, `.gnu_debugdata`) |

The pinned `libcxx` build (`org.lsposed.libcxx:libcxx:30.0.16248370`) is used by
LSPlant's Gradle/CMake build for the C++23 `std` module and static libc++; it
carries the LLVM `Apache-2.0 WITH LLVM-exception` license.

## ShadowHook local patch

The build applies `module/hook/patches/shadowhook-skip-linker-monitor.patch` to
the pinned ShadowHook source. ShadowHook's `shadowhook_init()` otherwise
unconditionally hooks linker64's `soinfo::call_constructors()` and
`call_destructors()`; under ReZygisk on Android 17 that step fails with
`SHADOWHOOK_ERRNO_INIT_LINKER` (12). The module does not use ShadowHook's
DL-init/fini callback API: LSPlant only calls `shadowhook_hook_func_addr()` on
already-loaded `libart.so` addresses, and that path does not use the linker
monitor. The patch skips only that unused init step; the inline hook engine is
unchanged. Source, patch and build script are in this repository.

## LGPL-3.0 note

LSPlant and DexBuilder are linked statically into the bridge shared library.
The complete corresponding source is publicly available at the pinned commits
above, and this repository contains the bridge source, the build script, and
the CMake integration needed to relink it. The module's own code remains MIT;
the combined bridge library is distributed under LGPL-3.0.

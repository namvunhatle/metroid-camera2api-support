# Third-party components

The ART bridge (`hook/<abi>.so`, built from `module/hook/`) statically links the
following projects. They are fetched by `.github/scripts/build-lsplant.sh` at
pinned commits; the license texts are in `licenses/`.

| Project | Version / commit | License | Use |
| --- | --- | --- | --- |
| [LSPlant](https://github.com/LSPosed/LSPlant) | `afa900775f9d3a39970b0d6b7c7d4202ded61042` | LGPL-3.0 | Java ART method hook (`lsplant::Init` / `lsplant::Hook`) |
| [DexBuilder](https://github.com/LSPosed/DexBuilder) | `ac7fb2230954ee311808bad469b0db501f31bfb8` (LSPlant submodule) | LGPL-3.0 (LICENSE file; some source headers still say AGPL from before the 2022 license switch) | Runtime stub dex generation inside LSPlant |
| [ShadowHook](https://github.com/bytedance/android-inline-hook) | `854c775c2c3676e57a0f383597ebf420b5204161` (v2.0.1) | MIT | Inline hook backend passed to LSPlant |
| [xDL](https://github.com/hexhacking/xDL) | `1e0b6254165a2ddcbd32f77a371700c69155acf8` (LSPlant test submodule) | MIT | `libart.so` symbol lookup (`.dynsym`, `.symtab`, `.gnu_debugdata`) |

The pinned `libcxx` build (`org.lsposed.libcxx:libcxx:30.0.16248370`) is used by
LSPlant's Gradle/CMake build for the C++23 `std` module and static libc++; it
carries the LLVM `Apache-2.0 WITH LLVM-exception` license.

## LGPL-3.0 note

LSPlant and DexBuilder are linked statically into the bridge shared library.
The complete corresponding source is publicly available at the pinned commits
above, and this repository contains the bridge source, the build script, and
the CMake integration needed to relink it. The module's own code remains MIT;
the combined bridge library is distributed under LGPL-3.0.

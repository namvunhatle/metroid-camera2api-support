#!/usr/bin/env bash
# Build the self-contained ART hook library (LSPlant + ShadowHook + xDL) for
# both module ABIs. Run only in CI: this needs Android NDK r30, CMake 3.31.6,
# JDK 21 and network access. It never touches a device.
set -euo pipefail

REPO_ROOT="${1:?usage: build-lsplant.sh <repo-root> <output-dir>}"
OUT_DIR="${2:?usage: build-lsplant.sh <repo-root> <output-dir>}"

LSPLANT_REPO="https://github.com/LSPosed/LSPlant.git"
LSPLANT_COMMIT="afa900775f9d3a39970b0d6b7c7d4202ded61042"
SHADOWHOOK_REPO="https://github.com/bytedance/android-inline-hook.git"
SHADOWHOOK_COMMIT="5a3721710b088435369fd79a2bb8f5b32df82dcd"

WORK="${WORK_DIR:-$(mktemp -d)}"
mkdir -p "${WORK}"
LS="${WORK}/LSPlant"
SH="${WORK}/shadowhook"
mkdir -p "${OUT_DIR}/hook"

echo "::group::Fetch pinned sources"
git clone --quiet "${LSPLANT_REPO}" "${LS}"
git -C "${LS}" checkout --quiet "${LSPLANT_COMMIT}"
git -C "${LS}" submodule update --init --recursive \
    lsplant/src/main/jni/external/dex_builder \
    test/src/main/jni/external/xDL

git clone --quiet "${SHADOWHOOK_REPO}" "${SH}"
git -C "${SH}" checkout --quiet "${SHADOWHOOK_COMMIT}"
# ReZygisk's linker hooks make ShadowHook's DL-init/fini monitor fail with
# errno 12 on Android 17. We do not use that monitor (LSPlant only needs
# address-based inline hooks), so skip it. See the patch header for details.
git -C "${SH}" apply \
    "${REPO_ROOT}/module/hook/patches/shadowhook-skip-linker-monitor.patch"
echo "::endgroup::"

JNI_DIR="${LS}/lsplant/src/main/jni"
CA="${JNI_DIR}/cameraaux"
rm -rf "${CA}"
mkdir -p "${CA}"

# Our bridge source + the prefix-capable xDL wrapper (same trick as LSPlant's
# own test: include xdl.c once, then add xdl_dsym_prefix()).
cp "${REPO_ROOT}/module/hook/bridge.cpp" "${CA}/bridge.cpp"
cp "${REPO_ROOT}/module/hook/CMakeLists.txt" "${CA}/CMakeLists.txt"
cp "${LS}/test/src/main/jni/xdl.c" "${CA}/xdl.c"
cp "${LS}/test/src/main/jni/xdl.h" "${CA}/xdl.h"

# Vendored source trees, laid out exactly as the includes expect.
cp -R "${SH}/shadowhook/src/main/cpp" "${CA}/shadowhook"
rm -rf "${CA}/shadowhook/third_party/xdl"  # use the pinned xDL below instead
cp -R "${LS}/test/src/main/jni/external/xDL" "${CA}/external-xdl-tmp"
mkdir -p "${CA}/external"
mv "${CA}/external-xdl-tmp" "${CA}/external/xDL"

# Build our target as part of LSPlant's own CMake project, so it inherits the
# cxx (libc++ static + std module) package that LSPlant was compiled with.
python3 - "${JNI_DIR}/CMakeLists.txt" <<'PY'
import sys
from pathlib import Path
p = Path(sys.argv[1])
s = p.read_text()
if "enable_language(ASM)" not in s:
    if "project(lsplant)" not in s:
        raise SystemExit("build-lsplant: project(lsplant) not found")
    s = s.replace("project(lsplant)", "project(lsplant)\nenable_language(ASM)", 1)
if "add_subdirectory(cameraaux)" not in s:
    s += "\n# Camera Aux Unlock ART hook bridge\nadd_subdirectory(cameraaux)\n"
p.write_text(s)
PY

# Only build the two ABIs the module ships; LSPlant otherwise builds five.
python3 - "${LS}/lsplant/build.gradle.kts" <<'PY'
import sys
from pathlib import Path
p = Path(sys.argv[1])
s = p.read_text()
needle = "    defaultConfig {\n        minSdk = androidMinSdkVersion\n    }"
replacement = (
    "    defaultConfig {\n"
    "        minSdk = androidMinSdkVersion\n"
    "        ndk { abiFilters += listOf(\"arm64-v8a\", \"armeabi-v7a\") }\n"
    "    }"
)
if needle not in s:
    raise SystemExit("build-lsplant: cannot patch lsplant/build.gradle.kts")
s = s.replace(needle, replacement)

# assembleStandalone resolves the native build through the release CMake
# variant, which otherwise gets the shared-runtime arguments. Force the
# self-contained (static libc++) configuration for both release and standalone.
release_old = (
    '            "debug", "release" -> {\n'
    '                arguments += "-DANDROID_STL=c++_shared"\n'
    '                arguments += "-DANDROID_SUPPORT_FLEXIBLE_PAGE_SIZES=ON"\n'
    '            }'
)
release_new = (
    '            "debug", "release" -> {\n'
    '                arguments += "-DANDROID_STL=none"\n'
    '                arguments += "-DLSPLANT_STANDALONE=ON"\n'
    '                arguments += "-DANDROID_SUPPORT_FLEXIBLE_PAGE_SIZES=ON"\n'
    '            }'
)
if release_old not in s:
    raise SystemExit("build-lsplant: cannot patch LSPlant release CMake args")
s = s.replace(release_old, release_new)

# Our target and the vendored C sources are not warning-free under every NDK;
# keep the upstream -Werror out of this build.
s = s.replace('            "-Werror",\n', '')
p.write_text(s)
PY

echo "::group::Build LSPlant + bridge"
cd "${LS}"
./gradlew --no-daemon :lsplant:assembleStandalone
echo "::endgroup::"

for abi in arm64-v8a armeabi-v7a; do
    lib=$(find "${LS}" -type f -name 'libcameraaux_hook.so' \
        -path "*${abi}*" -path '*[Ss]tandalone*' | head -1)
    if [ -z "${lib}" ]; then
        lib=$(find "${LS}" -type f -name 'libcameraaux_hook.so' \
            -path "*${abi}*" | head -1)
    fi
    if [ -z "${lib}" ]; then
        echo "::error::libcameraaux_hook.so for ${abi} was not produced" >&2
        find "${LS}" -name 'libcameraaux_hook*' >&2 || true
        exit 1
    fi
    cp "${lib}" "${OUT_DIR}/hook/${abi}.so"
done

ls -l "${OUT_DIR}/hook"

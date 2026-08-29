#!/usr/bin/env bash
set -euo pipefail

PROJECT_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
ANDROID_SDK="${ANDROID_SDK_ROOT:-${ANDROID_HOME:-}}"
ANDROID_NDK="${ANDROID_NDK_HOME:-${ANDROID_NDK_ROOT:-}}"
ANDROID_ABI="${ANDROID_ABI:-arm64-v8a}"
ANDROID_API="${ANDROID_API:-32}"
BUILD_TOOLS_VERSION="${ANDROID_BUILD_TOOLS_VERSION:-30.0.3}"

if [[ -z "${ANDROID_SDK}" || -z "${ANDROID_NDK}" ]]; then
  echo "ANDROID_SDK_ROOT (or ANDROID_HOME) and ANDROID_NDK_HOME are required" >&2
  exit 2
fi

D8="${ANDROID_SDK}/build-tools/${BUILD_TOOLS_VERSION}/d8"
if [[ ! -x "${D8}" ]]; then
  echo "d8 not found: ${D8}" >&2
  exit 2
fi

NATIVE_BUILD="${PROJECT_ROOT}/build/android-${ANDROID_ABI}"
JAVA_BUILD="${PROJECT_ROOT}/build/app-process"
mkdir -p "${NATIVE_BUILD}" "${JAVA_BUILD}/classes"

cmake -S "${PROJECT_ROOT}/app_process" -B "${NATIVE_BUILD}" -G Ninja \
  -DCMAKE_TOOLCHAIN_FILE="${ANDROID_NDK}/build/cmake/android.toolchain.cmake" \
  -DANDROID_ABI="${ANDROID_ABI}" \
  -DANDROID_PLATFORM="android-${ANDROID_API}" \
  -DANDROID_STL=c++_static \
  -DCMAKE_BUILD_TYPE=Release
cmake --build "${NATIVE_BUILD}" --parallel

javac --release 8 -d "${JAVA_BUILD}/classes" \
  "${PROJECT_ROOT}/app_process/java/io/github/hustuhao/psc/PersistentScreenCapture.java" \
  "${PROJECT_ROOT}/app_process/java/io/github/hustuhao/psc/SurfaceCaptureProbe.java"
jar --create --file "${JAVA_BUILD}/classes.jar" -C "${JAVA_BUILD}/classes" .
"${D8}" --min-api 30 \
  --output "${JAVA_BUILD}/persistent-screencap.jar" \
  "${JAVA_BUILD}/classes.jar"

echo "Built:"
echo "  ${NATIVE_BUILD}/libpersistent_screencap_app_process.so"
echo "  ${NATIVE_BUILD}/persistent_screencap_ctl"
echo "  ${JAVA_BUILD}/persistent-screencap.jar"

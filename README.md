# Android Persistent Screen Capture

Experimental Android 12 screen-capture service for automation, OCR and computer vision. It keeps a
SurfaceFlinger capture process alive, accepts one fresh-frame request at a time over a secured Unix
socket, and returns packed native 4-byte pixels with queue/capture/copy timing metadata.

This project tests one focused hypothesis: whether removing per-frame `/system/bin/screencap`
process/Binder initialization and exit improves latency stability. It does **not** claim to use a
lower-level source than Android's system screencap; both ultimately request a composed frame from
SurfaceFlinger.

## Status

- Target: Android 12 (`android-12.0.0_r1`).
- Builds: matching AOSP/Soong native backend, or Android 12 `app_process` compatibility backend.
- Protocol and CaptureActor host tests: supported by CMake.
- Output: native RGBA/RGBX-compatible 4-byte Android pixel format; inspect the format field.
- Validation: app_process backend tested on MuMu Android 12/API 32 arm64; see
  [measured results](docs/mumu-android12-results.md).
- Compatibility fallback: keep `/system/bin/screencap` available in the caller.

The service deliberately omits PNG, RGB24, LZ4, continuous streaming and resize in version 1. On an
in-device Unix socket path, these add CPU work or format conversion before evidence shows they help.

## Design

```text
Unix client threads
    │ validate / ping / write response
    ▼ bounded capture mailbox
Single CaptureActor worker
    ▼
Android 12 capture adapter
    ▼
GraphicBuffer/AHardwareBuffer lock → remove row padding → PSC1 response
```

- The process and Binder thread pool are initialized once.
- Every capture request asks SurfaceFlinger for a new frame; no stale-frame cache.
- Java capture failures retain the exception class, message, stack and cause chain in stderr and the
  bounded PSC1 error response.
- Only one capture call runs at once.
- CaptureActor queue, Surface capture, GraphicBuffer copy and total latency are reported separately.
- Socket I/O does not execute on the capture worker.
- Queue length, concurrent clients and I/O timeouts are bounded.
- Socket mode is `0600` by default or `0660` for one explicitly configured UID/GID.
- `SO_PEERCRED` rejects unexpected application UIDs.

See [architecture](docs/architecture.md) and the [PSC1 wire protocol](docs/protocol.md).

## Build in AOSP 12

An ordinary Android NDK build of the pure native adapter is intentionally unsupported because that
implementation depends on private platform libraries (`libgui`, `libui`, `libbinder`). Build it in the
same Android platform tree used for the target image whenever possible.

```bash
cd /path/to/aosp
source build/envsetup.sh
lunch <your-android-12-target>

git clone https://github.com/hustuhao/Android-persistent-screen-capture \
  external/Android-persistent-screen-capture

m persistent_screencap persistent_screencap_ctl
```

Typical output paths:

```text
out/target/product/<product>/system/bin/persistent_screencap
out/target/product/<product>/system/bin/persistent_screencap_ctl
```

Generic AOSP 12 binaries may not match an OEM ROM's private C++ ABI. A linker failure is a
compatibility result, not a reason to weaken Android linker/security policy.

## Build without an AOSP tree (Android 12 app_process)

The compatibility backend reflects Android 12's hidden Java `SurfaceControl` capture API and maps
the returned buffer through the public NDK `AHardwareBuffer` API. This avoids linking the executable
to an OEM's unstable `libgui` C++ ABI while retaining the same request-driven SurfaceFlinger capture
source and the same native Actor/Unix-socket server.

Requirements: Android SDK build-tools, Android NDK, CMake, Ninja and JDK 11+.

```bash
export ANDROID_SDK_ROOT=/path/to/android-sdk
export ANDROID_NDK_HOME="$ANDROID_SDK_ROOT/ndk/25.1.8937393"
./app_process/build.sh
```

The default target is `arm64-v8a`, API 32. Override it with `ANDROID_ABI`, `ANDROID_API` or
`ANDROID_BUILD_TOOLS_VERSION`.

Deploy and verify the SurfaceControl entry point:

```bash
adb push build/app-process/persistent-screencap.jar /data/local/tmp/
adb push build/android-arm64-v8a/libpersistent_screencap_app_process.so /data/local/tmp/
adb push build/android-arm64-v8a/persistent_screencap_ctl /data/local/tmp/
adb shell chmod 0755 /data/local/tmp/libpersistent_screencap_app_process.so \
  /data/local/tmp/persistent_screencap_ctl

adb shell 'CLASSPATH=/data/local/tmp/persistent-screencap.jar \
  app_process /system/bin io.github.hustuhao.psc.SurfaceCaptureProbe'
```

Start the service as root or shell:

```bash
adb shell 'PSC_NATIVE_LIBRARY=/data/local/tmp/libpersistent_screencap_app_process.so \
  CLASSPATH=/data/local/tmp/persistent-screencap.jar \
  app_process /system/bin io.github.hustuhao.psc.PersistentScreenCapture \
  --socket /data/local/tmp/persistent_screencap.sock --uid 0'
```

## Deploy and run

The server normally needs shell or root privileges to call the platform capture service. For an app
integration, run it as root and assign the socket to the app UID:

```bash
adb push out/target/product/<product>/system/bin/persistent_screencap /data/local/tmp/
adb push out/target/product/<product>/system/bin/persistent_screencap_ctl /data/local/tmp/
adb shell chmod 0755 /data/local/tmp/persistent_screencap \
  /data/local/tmp/persistent_screencap_ctl

adb shell su -c '/data/local/tmp/persistent_screencap \
  --socket /data/local/tmp/persistent_screencap.sock \
  --uid <APP_UID>'
```

For shell-only testing, start the server with `--uid 2000`.

```bash
adb shell /data/local/tmp/persistent_screencap \
  --socket /data/local/tmp/persistent_screencap.sock \
  --uid 2000
```

Capture one response:

```bash
adb exec-out /data/local/tmp/persistent_screencap_ctl \
  --socket /data/local/tmp/persistent_screencap.sock > frame.psc

python3 tools/decode_response.py frame.psc --output frame.rgba
```

Ping without capturing:

```bash
adb exec-out /data/local/tmp/persistent_screencap_ctl --ping > ping.psc
```

## A/B benchmark

The benchmark alternates the persistent backend and Android's raw system screencap, validates every
frame and reports host, queue, Surface capture and GraphicBuffer copy percentiles.

```bash
python3 tools/benchmark.py \
  --serial <ADB_SERIAL> \
  --count 50 \
  --warmup 5 \
  --json result.json
```

Run a drift-resistant system/persistent/system comparison:

```bash
python3 tools/benchmark_aba.py \
  --serial <ADB_SERIAL> \
  --count 50 \
  --warmup 5 \
  --json result.json
```

Do not interpret a single run as a performance conclusion. Use the same visible scene and an A-B-A
sequence, verify image content, then repeat a 300-second fixed-rate run. In particular, a persistent
client can remove process exit latency while SurfaceFlinger/GPU stalls inside `captureDisplay()` may
remain.

## Host tests

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
ctest --test-dir build --output-on-failure
python3 -m py_compile tools/*.py
python3 -m unittest discover -s tests -p 'test_*.py'
```

These tests validate the bounded protocol and single-worker actor. They do not compile private Android
APIs or prove runtime compatibility with a device.

## Roadmap

1. Run 300-second fixed-rate stability testing with frame-content, FD, thread and process-health gates.
2. Integrate the validated app_process backend with an Android automation app and measure the
   on-device socket-to-OpenCV path without ADB transfer overhead.
3. Build the pure native backend against a matching AOSP 12 tree and compare both persistent paths.
4. Add optional source crop or downscale only if downstream cost is material and coordinate semantics
   are specified.
5. Add additional Android platform adapters only when each has a reproducible build and device test.

## License and attribution

Apache License 2.0. The Android 12 capture sequence is adapted from AOSP `screencap`; see [NOTICE](NOTICE).

# Android Persistent Screen Capture

Experimental Android 12 screen-capture service for automation, OCR and computer vision. It keeps the
SurfaceFlinger capture client alive, accepts one fresh-frame request at a time over a secured Unix
socket, and returns packed native 4-byte pixels with queue/capture/copy timing metadata.

This project tests one focused hypothesis: whether removing per-frame `/system/bin/screencap`
process/Binder initialization and exit improves latency stability. It does **not** claim to use a
lower-level source than Android's system screencap; both use `ScreenshotClient` and SurfaceFlinger.

## Status

- Target: Android 12 (`android-12.0.0_r1`).
- Build: inside a matching AOSP source tree with Soong.
- Protocol and CaptureActor host tests: supported by CMake.
- Output: native RGBA/RGBX-compatible 4-byte Android pixel format; inspect the format field.
- Stability: prototype, not yet validated on a physical device or emulator.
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
ScreenshotClient::captureDisplay
    ▼
GraphicBuffer lock → remove row padding → PSC1 response
```

- The process and Binder thread pool are initialized once.
- Every capture request asks SurfaceFlinger for a new frame; no stale-frame cache.
- Only one capture call runs at once.
- CaptureActor queue, Surface capture, GraphicBuffer copy and total latency are reported separately.
- Socket I/O does not execute on the capture worker.
- Queue length, concurrent clients and I/O timeouts are bounded.
- Socket mode is `0600` by default or `0660` for one explicitly configured UID/GID.
- `SO_PEERCRED` rejects unexpected application UIDs.

See [architecture](docs/architecture.md) and the [PSC1 wire protocol](docs/protocol.md).

## Build in AOSP 12

An ordinary Android NDK build is intentionally unsupported because the implementation depends on
private platform libraries (`libgui`, `libui`, `libbinder`). Build it in the same Android platform tree
used for the target image whenever possible.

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

1. Build against an Android 12 platform tree and run the compatibility probe on MuMu Android 12.
2. Compare same-scene system Raw and persistent Raw with capture/copy/end-to-end percentiles.
3. Run 300-second fixed-rate stability testing with frame-content, FD, thread and process-health gates.
4. Add optional source crop or downscale only if downstream cost is material and coordinate semantics
   are specified.
5. Add additional Android platform adapters only when each has a reproducible build and device test.

## License and attribution

Apache License 2.0. The Android 12 capture sequence is adapted from AOSP `screencap`; see [NOTICE](NOTICE).

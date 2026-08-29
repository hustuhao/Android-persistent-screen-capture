# MuMu Android 12 validation

Date: 2026-08-29. This is an emulator compatibility and same-scene performance result, not a physical
device baseline.

## Environment

- MuMu, Android 12 / API 32, arm64-v8a
- Build fingerprint: `OnePlus/OnePlus8Pro/OnePlus8Pro:12/W528JS/2404021458:user/release-keys`
- Display: 720 × 1280, RGBA/RGBX-compatible format `1`
- Privilege: root ADB
- Visible scene: a live game main map
- Payload per frame: 3,686,400 bytes (packed rows, no stride padding)

## Compatibility findings

The original Android 9 arm64 `Android-fast-screen-capture` executable does not start on this Android
12 image. The dynamic linker reports the removed private symbol:

```text
cannot locate symbol "android::SurfaceComposerClient::getBuiltInDisplay(int)"
```

The app_process compatibility probe successfully captured a 720 × 1280, format-1 HardwareBuffer.
The decoded PSC1 frame was visually checked and matched the active game scene with correct geometry,
orientation and colors.

## A-B-A result

Command:

```bash
python3 tools/benchmark_aba.py \
  --serial 127.0.0.1:16416 \
  --count 50 \
  --warmup 5 \
  --timeout 5 \
  --json build/mumu-a12-aba.json
```

Each phase used 5 warmups followed by 50 measured frames. The tool checked every response, required
unchanged geometry across all phases and rejected empty or uniform sampled content.

| Metric | System A1 | Persistent B | System A2 |
|---|---:|---:|---:|
| Host mean | 114.93 ms | 89.65 ms | 116.03 ms |
| Host p50 | 114.22 ms | 89.72 ms | 114.77 ms |
| Host p95 | 120.27 ms | 92.47 ms | 123.83 ms |
| Host max | 126.18 ms | 93.64 ms | 126.33 ms |

Persistent internal timing:

| Stage | p50 | p95 | max |
|---|---:|---:|---:|
| Actor queue | 0.033 ms | 0.043 ms | 0.052 ms |
| Surface capture | 1.844 ms | 2.047 ms | 2.566 ms |
| HardwareBuffer map/copy/unlock/close | 1.816 ms | 2.089 ms | 2.303 ms |
| Service total | 3.738 ms | 4.093 ms | 4.551 ms |

Using the mean of the two surrounding system p50 values, the persistent host path reduced latency by
24.77 ms, or 21.6%. The service itself used only 3.74 ms p50; most of the remaining host latency is
the 3.52 MiB response crossing the client and ADB boundary. An in-app Unix-socket consumer should be
measured separately before claiming the same end-to-end gain for OCR or OpenCV.

## Current conclusion

On this Android 12 emulator, persistence removes meaningful per-request process/setup overhead and
substantially tightens the observed tail. It does not make SurfaceFlinger inherently faster and does
not yet prove 300-second stability, physical-device portability, or the full screenshot-to-Lua path.

## Resource pressure smoke

The final reproducible build-script artifacts completed two additional 100-frame persistent/system
alternating rounds without a capture failure. Persistent host p50 was 90.53 ms in round 1 and
90.40 ms in round 2; system p50 was 113.07 ms and 113.20 ms.

Process health around the 200 persistent captures:

| State | File descriptors | Threads | RSS | RSS high-water mark |
|---|---:|---:|---:|---:|
| Before | 38 | 16 | 115,056 KiB | 122,084 KiB |
| After 100 | 40 | 16 | 115,352 KiB | 122,400 KiB |
| After 200 | 40 | 16 | 115,068 KiB | 122,400 KiB |

The two extra descriptors were a one-time lazy initialization high-water mark: they did not grow in
the second round. Threads remained constant and RSS returned near its starting value. This rules out
an obvious per-capture FD, thread or frame-buffer leak over 200 requests, but it is not a substitute
for the planned 300-second fixed-rate soak.

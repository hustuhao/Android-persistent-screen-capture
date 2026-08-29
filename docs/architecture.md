# Architecture

```text
App / pscctl
    │ one fresh-frame request per Unix connection
    ▼
Socket I/O thread ── ping / validation / response
    │
    ▼ bounded mailbox
Single CaptureActor worker
    │
    ▼
Android 12 capture adapter
    ├─ AOSP native: ScreenshotClient::captureDisplay
    └─ app_process: SurfaceControl.captureDisplay
    │
    ▼
SurfaceFlinger → GraphicBuffer/AHardwareBuffer → packed native 4-byte pixels
```

The server is persistent, but frame production is request-driven. It does not continuously capture,
return stale frames, build an unbounded queue or compress data. This matches automation workloads
where every OCR/OpenCV decision needs a fresh screen state.

## Why no RGB24 or LZ4 in version 1

RobotHelper consumes frames on the same Android device through a Unix socket and converts them into
`ARGB_8888 Bitmap`. RGB24 would require another conversion and LZ4 would trade CPU for bandwidth that
is already local. Both can be added later only after measurements show a benefit.

## Compatibility boundary

`ScreenshotClient`, `SurfaceComposerClient` and `GraphicBuffer` are Android platform APIs, not stable
NDK APIs. The pure native binary must be built inside a matching AOSP platform tree. The Android 12
app_process adapter avoids that link-time boundary by reflecting the ROM's own hidden Java
`SurfaceControl` API, then maps the result with the public NDK `AHardwareBuffer` API. Hidden Java APIs
remain version-specific, so Android 12 is still the only target and `/system/bin/screencap` remains
the compatibility fallback.

Both adapters feed the same `CaptureBackend` contract. The CaptureActor, bounded queue, peer checks,
wire protocol and client are shared. Neither adapter continuously captures or caches a stale frame.

## Security boundary

The server creates a `0600` socket by default. Passing `--uid` changes ownership to that UID/GID and
mode to `0660`; accepted peers are then checked with `SO_PEERCRED`. Root is always accepted. The
project deliberately does not use a world-writable `0777` socket.

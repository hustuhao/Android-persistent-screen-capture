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
ScreenshotClient::captureDisplay
    │
    ▼
SurfaceFlinger → GraphicBuffer → packed native 4-byte pixels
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
NDK APIs. The binary must be built inside a matching AOSP platform tree. Android 12 is the first and
only target of this prototype. OEM or emulator framework ABI differences can still prevent a binary
built from generic AOSP from running; `/system/bin/screencap` remains the compatibility fallback.

## Security boundary

The server creates a `0600` socket by default. Passing `--uid` changes ownership to that UID/GID and
mode to `0660`; accepted peers are then checked with `SO_PEERCRED`. Root is always accepted. The
project deliberately does not use a world-writable `0777` socket.

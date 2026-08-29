# PSC1 protocol

PSC1 is a bounded little-endian request/response protocol over an Android filesystem Unix socket.
Each connection carries exactly one request and one response. This keeps timeout, ownership and frame
freshness semantics explicit.

## Request

Fixed 16-byte header:

| Offset | Type | Field |
|---:|---|---|
| 0 | `char[4]` | `PSC1` |
| 4 | `u16` | version, currently `1` |
| 6 | `u16` | action: `1=capture`, `2=ping` |
| 8 | `u32` | flags, must currently be zero |
| 12 | `u32` | caller request ID |

## Response

Fixed 88-byte header followed by `error_size` bytes of UTF-8 error text and `payload_size` bytes of
pixel data.

| Offset | Type | Field |
|---:|---|---|
| 0 | `char[4]` | `PSC1` |
| 4 | `u16` | version |
| 6 | `u16` | status |
| 8 | `u16` | echoed action |
| 10 | `u16` | reserved |
| 12 | `u32` | echoed request ID |
| 16 | `u32` | response header size, currently `88` |
| 20 | `u64` | payload size |
| 28 | `u32` | width |
| 32 | `u32` | height |
| 36 | `u32` | payload stride in pixels |
| 40 | `u32` | Android pixel format |
| 44 | `u32` | Android dataspace |
| 48 | `u64` | CaptureActor queue wait in ns |
| 56 | `u64` | SurfaceFlinger capture latency in ns |
| 64 | `u64` | GraphicBuffer lock and packed-row copy latency in ns |
| 72 | `u64` | queue plus backend total latency in ns |
| 80 | `u32` | error text size |
| 84 | `u32` | reserved |

Successful capture payloads contain packed rows with GraphicBuffer stride padding removed. Version 1
accepts only 4-byte Android pixel formats; consumers must inspect `pixel_format` instead of assuming
channel ordering.

Limits: error text 4 KiB, payload 256 MiB, capture queue and active client count are configured at
server startup.

The Android `app_process` backend includes the Java exception class, message, stack and cause chain
in capture-failure error text when `SurfaceControl.captureDisplay()` or `HardwareBuffer.close()`
throws. The service writes the complete stack to stderr and truncates the PSC1 error at a valid UTF-8
boundary to the 4 KiB protocol limit.

// Copyright 2026 hustuhao
// SPDX-License-Identifier: Apache-2.0
//
// The capture sequence follows Android 12's Apache-2.0 licensed
// frameworks/base/cmds/screencap implementation, adapted into a persistent
// request-driven backend. See NOTICE for the upstream reference.

#include "capture_backend.h"

#include <gui/ISurfaceComposer.h>
#include <gui/SurfaceComposerClient.h>
#include <gui/SyncScreenCaptureListener.h>
#include <ui/GraphicBuffer.h>
#include <ui/PixelFormat.h>

#include <chrono>
#include <cstring>
#include <limits>
#include <optional>
#include <utility>

namespace psc {
namespace {

using Clock = std::chrono::steady_clock;

std::uint64_t elapsedNs(Clock::time_point start, Clock::time_point end) {
  return static_cast<std::uint64_t>(
      std::chrono::duration_cast<std::chrono::nanoseconds>(end - start)
          .count());
}

class BufferLock final {
public:
  explicit BufferLock(android::sp<android::GraphicBuffer> buffer)
      : buffer_(std::move(buffer)) {}

  ~BufferLock() {
    if (locked_)
      buffer_->unlock();
  }

  android::status_t lock(void **pixels) {
    const auto status =
        buffer_->lock(android::GraphicBuffer::USAGE_SW_READ_OFTEN, pixels);
    locked_ = status == android::NO_ERROR;
    return status;
  }

private:
  android::sp<android::GraphicBuffer> buffer_;
  bool locked_ = false;
};

class Android12SurfaceCaptureBackend final : public CaptureBackend {
public:
  explicit Android12SurfaceCaptureBackend(android::PhysicalDisplayId display_id)
      : display_id_(display_id) {}

  Response capture(std::uint32_t request_id) override {
    Response response;
    response.action = Action::kCapture;
    response.request_id = request_id;
    const auto total_start = Clock::now();

    const auto capture_start = Clock::now();
    android::sp<android::SyncScreenCaptureListener> listener =
        new android::SyncScreenCaptureListener();
    const auto submit_status =
        android::ScreenshotClient::captureDisplay(display_id_.value, listener);
    if (submit_status != android::NO_ERROR) {
      return failure(request_id,
                     "ScreenshotClient::captureDisplay failed: " +
                         std::to_string(submit_status),
                     total_start);
    }

    android::ScreenCaptureResults capture_results = listener->waitForResults();
    const auto capture_end = Clock::now();
    response.capture_ns = elapsedNs(capture_start, capture_end);
    if (capture_results.result != android::NO_ERROR ||
        capture_results.buffer == nullptr) {
      return failure(request_id,
                     "SurfaceFlinger returned no frame: " +
                         std::to_string(capture_results.result),
                     total_start, response.capture_ns);
    }

    const android::sp<android::GraphicBuffer> &buffer = capture_results.buffer;
    const auto width = buffer->getWidth();
    const auto height = buffer->getHeight();
    const auto stride = buffer->getStride();
    const auto format = buffer->getPixelFormat();
    const auto bytes_per_pixel = android::bytesPerPixel(format);
    if (width == 0 || height == 0 || stride < width || bytes_per_pixel != 4) {
      return failure(request_id,
                     "unsupported GraphicBuffer geometry or pixel format",
                     total_start, response.capture_ns);
    }
    const auto max_size = std::numeric_limits<std::size_t>::max();
    const auto bpp = static_cast<std::size_t>(bytes_per_pixel);
    if (static_cast<std::size_t>(width) > max_size / bpp ||
        static_cast<std::size_t>(stride) > max_size / bpp) {
      return failure(request_id, "frame size overflow", total_start,
                     response.capture_ns);
    }

    void *pixels = nullptr;
    BufferLock lock(buffer);
    const auto copy_start = Clock::now();
    const auto lock_status = lock.lock(&pixels);
    if (lock_status != android::NO_ERROR || pixels == nullptr) {
      return failure(request_id,
                     "GraphicBuffer::lock failed: " +
                         std::to_string(lock_status),
                     total_start, response.capture_ns);
    }

    const std::size_t row_size = static_cast<std::size_t>(width) * bpp;
    if (static_cast<std::size_t>(height) > max_size / row_size) {
      return failure(request_id, "frame size overflow", total_start,
                     response.capture_ns);
    }
    const std::size_t frame_size = row_size * height;
    if (frame_size > kMaxPayloadSize) {
      return failure(request_id, "frame exceeds PSC1 payload limit",
                     total_start, response.capture_ns);
    }
    const std::size_t source_stride = static_cast<std::size_t>(stride) * bpp;
    response.payload.resize(frame_size);
    const auto *source = static_cast<const std::uint8_t *>(pixels);
    auto *destination = response.payload.data();
    for (std::uint32_t row = 0; row < height; ++row) {
      std::memcpy(destination + static_cast<std::size_t>(row) * row_size,
                  source + static_cast<std::size_t>(row) * source_stride,
                  row_size);
    }
    const auto copy_end = Clock::now();

    response.status = Status::kOk;
    response.width = width;
    response.height = height;
    response.stride_pixels =
        width; // Wire payload removes GraphicBuffer row padding.
    response.pixel_format = static_cast<std::uint32_t>(format);
    response.dataspace =
        static_cast<std::uint32_t>(capture_results.capturedDataspace);
    response.copy_ns = elapsedNs(copy_start, copy_end);
    response.total_ns = elapsedNs(total_start, copy_end);
    return response;
  }

private:
  static Response failure(std::uint32_t request_id, std::string error,
                          Clock::time_point total_start,
                          std::uint64_t capture_ns = 0) {
    Response response;
    response.status = Status::kCaptureFailed;
    response.action = Action::kCapture;
    response.request_id = request_id;
    response.capture_ns = capture_ns;
    response.total_ns = elapsedNs(total_start, Clock::now());
    response.error = std::move(error);
    return response;
  }

  android::PhysicalDisplayId display_id_;
};

} // namespace

std::unique_ptr<CaptureBackend>
createAndroid12SurfaceCaptureBackend(std::string *error) {
  const std::optional<android::PhysicalDisplayId> display_id =
      android::SurfaceComposerClient::getInternalDisplayId();
  if (!display_id) {
    if (error != nullptr)
      *error = "SurfaceComposerClient returned no internal display";
    return nullptr;
  }
  return std::make_unique<Android12SurfaceCaptureBackend>(*display_id);
}

} // namespace psc

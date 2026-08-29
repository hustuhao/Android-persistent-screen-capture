// Copyright 2026 hustuhao
// SPDX-License-Identifier: Apache-2.0

#include "psc/protocol.h"

#include <algorithm>
#include <array>
#include <limits>

namespace psc {
namespace {

constexpr std::array<std::uint8_t, 4> kMagic = {'P', 'S', 'C', '1'};

std::uint16_t readU16(const std::uint8_t *data) {
  return static_cast<std::uint16_t>(data[0]) |
         static_cast<std::uint16_t>(data[1]) << 8U;
}

std::uint32_t readU32(const std::uint8_t *data) {
  return static_cast<std::uint32_t>(data[0]) |
         static_cast<std::uint32_t>(data[1]) << 8U |
         static_cast<std::uint32_t>(data[2]) << 16U |
         static_cast<std::uint32_t>(data[3]) << 24U;
}

std::uint64_t readU64(const std::uint8_t *data) {
  return static_cast<std::uint64_t>(readU32(data)) |
         static_cast<std::uint64_t>(readU32(data + 4)) << 32U;
}

void writeU16(std::vector<std::uint8_t> *data, std::size_t offset,
              std::uint16_t value) {
  (*data)[offset] = static_cast<std::uint8_t>(value);
  (*data)[offset + 1] = static_cast<std::uint8_t>(value >> 8U);
}

void writeU32(std::vector<std::uint8_t> *data, std::size_t offset,
              std::uint32_t value) {
  (*data)[offset] = static_cast<std::uint8_t>(value);
  (*data)[offset + 1] = static_cast<std::uint8_t>(value >> 8U);
  (*data)[offset + 2] = static_cast<std::uint8_t>(value >> 16U);
  (*data)[offset + 3] = static_cast<std::uint8_t>(value >> 24U);
}

void writeU64(std::vector<std::uint8_t> *data, std::size_t offset,
              std::uint64_t value) {
  writeU32(data, offset, static_cast<std::uint32_t>(value));
  writeU32(data, offset + 4, static_cast<std::uint32_t>(value >> 32U));
}

bool hasMagic(const std::uint8_t *data) {
  return std::equal(kMagic.begin(), kMagic.end(), data);
}

void writeMagic(std::vector<std::uint8_t> *data) {
  std::copy(kMagic.begin(), kMagic.end(), data->begin());
}

} // namespace

bool decodeRequest(const std::uint8_t *data, std::size_t size, Request *request,
                   std::string *error) {
  if (data == nullptr || request == nullptr || size != kRequestHeaderSize) {
    if (error != nullptr)
      *error = "request header must be exactly 16 bytes";
    return false;
  }
  if (!hasMagic(data)) {
    if (error != nullptr)
      *error = "invalid request magic";
    return false;
  }
  const auto version = readU16(data + 4);
  if (version != kProtocolVersion) {
    if (error != nullptr)
      *error = "unsupported protocol version";
    return false;
  }
  const auto action = readU16(data + 6);
  if (action != static_cast<std::uint16_t>(Action::kCapture) &&
      action != static_cast<std::uint16_t>(Action::kPing)) {
    if (error != nullptr)
      *error = "unsupported action";
    return false;
  }
  if (readU32(data + 8) != 0) {
    if (error != nullptr)
      *error = "unsupported request flags";
    return false;
  }
  request->action = static_cast<Action>(action);
  request->flags = readU32(data + 8);
  request->request_id = readU32(data + 12);
  return true;
}

std::vector<std::uint8_t> encodeRequest(const Request &request) {
  std::vector<std::uint8_t> data(kRequestHeaderSize, 0);
  writeMagic(&data);
  writeU16(&data, 4, kProtocolVersion);
  writeU16(&data, 6, static_cast<std::uint16_t>(request.action));
  writeU32(&data, 8, request.flags);
  writeU32(&data, 12, request.request_id);
  return data;
}

bool decodeResponseHeader(const std::uint8_t *data, std::size_t size,
                          Response *response, std::uint64_t *payload_size,
                          std::uint32_t *error_size, std::string *error) {
  if (data == nullptr || response == nullptr || payload_size == nullptr ||
      error_size == nullptr || size < kResponseHeaderSize) {
    if (error != nullptr)
      *error = "response header is shorter than 88 bytes";
    return false;
  }
  if (!hasMagic(data)) {
    if (error != nullptr)
      *error = "invalid response magic";
    return false;
  }
  if (readU16(data + 4) != kProtocolVersion) {
    if (error != nullptr)
      *error = "unsupported protocol version";
    return false;
  }
  const auto status = readU16(data + 6);
  if (status > static_cast<std::uint16_t>(Status::kInternalError)) {
    if (error != nullptr)
      *error = "invalid response status";
    return false;
  }
  const auto action = readU16(data + 8);
  if (action != static_cast<std::uint16_t>(Action::kCapture) &&
      action != static_cast<std::uint16_t>(Action::kPing)) {
    if (error != nullptr)
      *error = "invalid response action";
    return false;
  }
  if (readU32(data + 16) != kResponseHeaderSize) {
    if (error != nullptr)
      *error = "invalid response header size";
    return false;
  }
  const auto encoded_payload_size = readU64(data + 20);
  const auto encoded_error_size = readU32(data + 80);
  if (encoded_payload_size > kMaxPayloadSize ||
      encoded_error_size > kMaxErrorSize) {
    if (error != nullptr)
      *error = "response exceeds protocol limits";
    return false;
  }
  response->status = static_cast<Status>(status);
  response->action = static_cast<Action>(action);
  response->request_id = readU32(data + 12);
  response->width = readU32(data + 28);
  response->height = readU32(data + 32);
  response->stride_pixels = readU32(data + 36);
  response->pixel_format = readU32(data + 40);
  response->dataspace = readU32(data + 44);
  response->queue_wait_ns = readU64(data + 48);
  response->capture_ns = readU64(data + 56);
  response->copy_ns = readU64(data + 64);
  response->total_ns = readU64(data + 72);
  *payload_size = encoded_payload_size;
  *error_size = encoded_error_size;
  return true;
}

std::vector<std::uint8_t> encodeResponseHeader(const Response &response) {
  std::vector<std::uint8_t> data(kResponseHeaderSize, 0);
  writeMagic(&data);
  writeU16(&data, 4, kProtocolVersion);
  writeU16(&data, 6, static_cast<std::uint16_t>(response.status));
  writeU16(&data, 8, static_cast<std::uint16_t>(response.action));
  writeU32(&data, 12, response.request_id);
  writeU32(&data, 16, static_cast<std::uint32_t>(kResponseHeaderSize));
  writeU64(&data, 20, response.payload.size());
  writeU32(&data, 28, response.width);
  writeU32(&data, 32, response.height);
  writeU32(&data, 36, response.stride_pixels);
  writeU32(&data, 40, response.pixel_format);
  writeU32(&data, 44, response.dataspace);
  writeU64(&data, 48, response.queue_wait_ns);
  writeU64(&data, 56, response.capture_ns);
  writeU64(&data, 64, response.copy_ns);
  writeU64(&data, 72, response.total_ns);
  writeU32(&data, 80,
           static_cast<std::uint32_t>(
               std::min(response.error.size(), kMaxErrorSize)));
  return data;
}

const char *statusName(Status status) {
  switch (status) {
  case Status::kOk:
    return "ok";
  case Status::kInvalidRequest:
    return "invalid_request";
  case Status::kUnsupportedVersion:
    return "unsupported_version";
  case Status::kUnsupportedAction:
    return "unsupported_action";
  case Status::kBusy:
    return "busy";
  case Status::kCaptureFailed:
    return "capture_failed";
  case Status::kPermissionDenied:
    return "permission_denied";
  case Status::kInternalError:
    return "internal_error";
  }
  return "unknown";
}

} // namespace psc

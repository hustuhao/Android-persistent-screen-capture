// Copyright 2026 hustuhao
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace psc {

constexpr std::uint16_t kProtocolVersion = 1;
constexpr std::size_t kRequestHeaderSize = 16;
constexpr std::size_t kResponseHeaderSize = 88;
constexpr std::size_t kMaxErrorSize = 4096;
constexpr std::uint64_t kMaxPayloadSize = 256ULL * 1024ULL * 1024ULL;

enum class Action : std::uint16_t {
  kCapture = 1,
  kPing = 2,
};

enum class Status : std::uint16_t {
  kOk = 0,
  kInvalidRequest = 1,
  kUnsupportedVersion = 2,
  kUnsupportedAction = 3,
  kBusy = 4,
  kCaptureFailed = 5,
  kPermissionDenied = 6,
  kInternalError = 7,
};

struct Request {
  Action action = Action::kCapture;
  std::uint32_t flags = 0;
  std::uint32_t request_id = 0;
};

struct Response {
  Status status = Status::kOk;
  Action action = Action::kCapture;
  std::uint32_t request_id = 0;
  std::uint32_t width = 0;
  std::uint32_t height = 0;
  std::uint32_t stride_pixels = 0;
  std::uint32_t pixel_format = 0;
  std::uint32_t dataspace = 0;
  std::uint64_t queue_wait_ns = 0;
  std::uint64_t capture_ns = 0;
  std::uint64_t copy_ns = 0;
  std::uint64_t total_ns = 0;
  std::string error;
  std::vector<std::uint8_t> payload;
};

bool decodeRequest(const std::uint8_t *data, std::size_t size, Request *request,
                   std::string *error);
std::vector<std::uint8_t> encodeRequest(const Request &request);

bool decodeResponseHeader(const std::uint8_t *data, std::size_t size,
                          Response *response, std::uint64_t *payload_size,
                          std::uint32_t *error_size, std::string *error);
std::vector<std::uint8_t> encodeResponseHeader(const Response &response);

const char *statusName(Status status);

} // namespace psc

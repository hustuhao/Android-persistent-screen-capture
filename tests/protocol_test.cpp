// Copyright 2026 hustuhao
// SPDX-License-Identifier: Apache-2.0

#include "psc/protocol.h"

#include <cstdint>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

void check(bool condition, const char *expression) {
  if (!condition)
    throw std::runtime_error(expression);
}

#define CHECK(expression) check((expression), #expression)

void testRequestRoundTrip() {
  psc::Request expected;
  expected.action = psc::Action::kPing;
  expected.flags = 0;
  expected.request_id = 42;
  const std::vector<std::uint8_t> bytes = psc::encodeRequest(expected);
  CHECK(bytes.size() == psc::kRequestHeaderSize);

  psc::Request actual;
  std::string error;
  CHECK(psc::decodeRequest(bytes.data(), bytes.size(), &actual, &error));
  CHECK(actual.action == expected.action);
  CHECK(actual.flags == expected.flags);
  CHECK(actual.request_id == expected.request_id);
}

void testRejectsMalformedRequests() {
  psc::Request request;
  std::string error;
  std::vector<std::uint8_t> bytes(psc::kRequestHeaderSize, 0);
  CHECK(!psc::decodeRequest(bytes.data(), bytes.size(), &request, &error));

  bytes = psc::encodeRequest({});
  bytes[4] = 99;
  CHECK(!psc::decodeRequest(bytes.data(), bytes.size(), &request, &error));

  bytes = psc::encodeRequest({});
  bytes[6] = 99;
  CHECK(!psc::decodeRequest(bytes.data(), bytes.size(), &request, &error));

  bytes = psc::encodeRequest({});
  bytes[8] = 1;
  CHECK(!psc::decodeRequest(bytes.data(), bytes.size(), &request, &error));

  bytes = psc::encodeRequest({});
  CHECK(!psc::decodeRequest(bytes.data(), bytes.size() - 1, &request, &error));
}

void testResponseHeaderRoundTrip() {
  psc::Response expected;
  expected.status = psc::Status::kOk;
  expected.action = psc::Action::kCapture;
  expected.request_id = 7;
  expected.width = 720;
  expected.height = 1280;
  expected.stride_pixels = 720;
  expected.pixel_format = 1;
  expected.dataspace = 142671872;
  expected.queue_wait_ns = 100'000;
  expected.capture_ns = 31'000'000;
  expected.copy_ns = 2'000'000;
  expected.total_ns = 33'500'000;
  expected.error = "none";
  expected.payload.resize(720 * 1280 * 4);

  const std::vector<std::uint8_t> bytes = psc::encodeResponseHeader(expected);
  CHECK(bytes.size() == psc::kResponseHeaderSize);
  psc::Response actual;
  std::uint64_t payload_size = 0;
  std::uint32_t error_size = 0;
  std::string error;
  CHECK(psc::decodeResponseHeader(bytes.data(), bytes.size(), &actual,
                                  &payload_size, &error_size, &error));
  CHECK(actual.status == expected.status);
  CHECK(actual.action == expected.action);
  CHECK(actual.request_id == expected.request_id);
  CHECK(actual.width == expected.width);
  CHECK(actual.height == expected.height);
  CHECK(actual.stride_pixels == expected.stride_pixels);
  CHECK(actual.pixel_format == expected.pixel_format);
  CHECK(actual.dataspace == expected.dataspace);
  CHECK(actual.queue_wait_ns == expected.queue_wait_ns);
  CHECK(actual.capture_ns == expected.capture_ns);
  CHECK(actual.copy_ns == expected.copy_ns);
  CHECK(actual.total_ns == expected.total_ns);
  CHECK(payload_size == expected.payload.size());
  CHECK(error_size == expected.error.size());
}

void testResponseLimitValidation() {
  psc::Response response;
  std::vector<std::uint8_t> bytes = psc::encodeResponseHeader(response);
  bytes[20] = 0xff;
  bytes[21] = 0xff;
  bytes[22] = 0xff;
  bytes[23] = 0xff;
  bytes[24] = 0xff;
  psc::Response decoded;
  std::uint64_t payload_size = 0;
  std::uint32_t error_size = 0;
  std::string error;
  CHECK(!psc::decodeResponseHeader(bytes.data(), bytes.size(), &decoded,
                                   &payload_size, &error_size, &error));
}

} // namespace

int main() {
  testRequestRoundTrip();
  testRejectsMalformedRequests();
  testResponseHeaderRoundTrip();
  testResponseLimitValidation();
  std::cout << "protocol tests passed\n";
  return 0;
}

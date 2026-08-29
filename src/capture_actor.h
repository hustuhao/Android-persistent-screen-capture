// Copyright 2026 hustuhao
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include "capture_backend.h"

#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <deque>
#include <future>
#include <memory>
#include <mutex>
#include <optional>
#include <thread>

namespace psc {

class CaptureActor final {
public:
  CaptureActor(std::unique_ptr<CaptureBackend> backend,
               std::size_t queue_capacity);
  ~CaptureActor();

  CaptureActor(const CaptureActor &) = delete;
  CaptureActor &operator=(const CaptureActor &) = delete;

  std::optional<std::future<Response>> submit(std::uint32_t request_id);

private:
  struct Job {
    std::uint32_t request_id;
    std::chrono::steady_clock::time_point enqueued_at;
    std::promise<Response> promise;
  };

  void run();

  std::unique_ptr<CaptureBackend> backend_;
  const std::size_t queue_capacity_;
  std::mutex mutex_;
  std::condition_variable condition_;
  std::deque<Job> jobs_;
  bool stopping_ = false;
  std::thread worker_;
};

} // namespace psc

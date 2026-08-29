// Copyright 2026 hustuhao
// SPDX-License-Identifier: Apache-2.0

#include "capture_actor.h"

#include <exception>
#include <utility>

namespace psc {

CaptureActor::CaptureActor(std::unique_ptr<CaptureBackend> backend,
                           std::size_t queue_capacity)
    : backend_(std::move(backend)), queue_capacity_(queue_capacity),
      worker_(&CaptureActor::run, this) {}

CaptureActor::~CaptureActor() {
  {
    std::lock_guard<std::mutex> lock(mutex_);
    stopping_ = true;
  }
  condition_.notify_all();
  if (worker_.joinable())
    worker_.join();
}

std::optional<std::future<Response>>
CaptureActor::submit(std::uint32_t request_id) {
  std::lock_guard<std::mutex> lock(mutex_);
  if (stopping_ || jobs_.size() >= queue_capacity_)
    return std::nullopt;
  Job job{request_id, std::chrono::steady_clock::now(),
          std::promise<Response>()};
  std::future<Response> future = job.promise.get_future();
  jobs_.push_back(std::move(job));
  condition_.notify_one();
  return std::optional<std::future<Response>>(std::move(future));
}

void CaptureActor::run() {
  for (;;) {
    Job job{};
    {
      std::unique_lock<std::mutex> lock(mutex_);
      condition_.wait(lock, [this] { return stopping_ || !jobs_.empty(); });
      if (stopping_ && jobs_.empty())
        return;
      job = std::move(jobs_.front());
      jobs_.pop_front();
    }

    const auto started_at = std::chrono::steady_clock::now();
    const auto queue_wait_ns = static_cast<std::uint64_t>(
        std::chrono::duration_cast<std::chrono::nanoseconds>(started_at -
                                                             job.enqueued_at)
            .count());
    try {
      Response response = backend_->capture(job.request_id);
      response.queue_wait_ns = queue_wait_ns;
      response.total_ns += queue_wait_ns;
      job.promise.set_value(std::move(response));
    } catch (const std::exception &exception) {
      Response response;
      response.status = Status::kInternalError;
      response.action = Action::kCapture;
      response.request_id = job.request_id;
      response.queue_wait_ns = queue_wait_ns;
      response.total_ns = queue_wait_ns;
      response.error = exception.what();
      job.promise.set_value(std::move(response));
    } catch (...) {
      Response response;
      response.status = Status::kInternalError;
      response.action = Action::kCapture;
      response.request_id = job.request_id;
      response.queue_wait_ns = queue_wait_ns;
      response.total_ns = queue_wait_ns;
      response.error = "capture backend threw an unknown exception";
      job.promise.set_value(std::move(response));
    }
  }
}

} // namespace psc

// Copyright 2026 hustuhao
// SPDX-License-Identifier: Apache-2.0

#include "capture_actor.h"

#include <atomic>
#include <chrono>
#include <future>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <thread>

namespace {

void check(bool condition, const char *expression) {
  if (!condition)
    throw std::runtime_error(expression);
}

#define CHECK(expression) check((expression), #expression)

class FakeBackend final : public psc::CaptureBackend {
public:
  psc::Response capture(std::uint32_t request_id) override {
    const int active = active_.fetch_add(1) + 1;
    int observed = max_active_.load();
    while (active > observed &&
           !max_active_.compare_exchange_weak(observed, active)) {
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(5));
    active_.fetch_sub(1);

    psc::Response response;
    response.status = psc::Status::kOk;
    response.request_id = request_id;
    return response;
  }

  int maxActive() const { return max_active_.load(); }

private:
  std::atomic<int> active_{0};
  std::atomic<int> max_active_{0};
};

void testSerializesCaptures() {
  auto backend = std::make_unique<FakeBackend>();
  FakeBackend *backend_pointer = backend.get();
  psc::CaptureActor actor(std::move(backend), 8);
  auto first = actor.submit(1);
  auto second = actor.submit(2);
  auto third = actor.submit(3);
  CHECK(first.has_value());
  CHECK(second.has_value());
  CHECK(third.has_value());
  CHECK(first->get().request_id == 1);
  CHECK(second->get().request_id == 2);
  CHECK(third->get().request_id == 3);
  CHECK(backend_pointer->maxActive() == 1);
}

void testRejectsWhenQueueIsFull() {
  auto backend = std::make_unique<FakeBackend>();
  psc::CaptureActor actor(std::move(backend), 1);
  auto first = actor.submit(1);
  CHECK(first.has_value());
  // The worker may consume the first job immediately. Keep submitting until one
  // is rejected, proving that the queue is bounded without relying on exact
  // scheduling.
  bool rejected = false;
  for (std::uint32_t id = 2; id < 1000 && !rejected; ++id) {
    auto result = actor.submit(id);
    if (!result.has_value())
      rejected = true;
  }
  CHECK(rejected);
  first->wait();
}

} // namespace

int main() {
  testSerializesCaptures();
  testRejectsWhenQueueIsFull();
  std::cout << "capture actor tests passed\n";
  return 0;
}

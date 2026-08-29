// Copyright 2026 hustuhao
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include "capture_actor.h"

#include <atomic>
#include <condition_variable>
#include <cstddef>
#include <mutex>
#include <string>

namespace psc {

struct ServerOptions {
  std::string socket_path = "/data/local/tmp/persistent_screencap.sock";
  int allowed_uid = -1;
  std::size_t max_clients = 16;
  int io_timeout_seconds = 10;
};

class Server final {
public:
  Server(ServerOptions options, CaptureActor *actor);
  ~Server();

  Server(const Server &) = delete;
  Server &operator=(const Server &) = delete;

  bool run(std::string *error);

private:
  bool configureSocket(std::string *error);
  void handleClient(int client_fd);
  bool peerAllowed(int client_fd) const;
  bool sendResponse(int client_fd, const Response &response) const;

  ServerOptions options_;
  CaptureActor *actor_;
  int listener_fd_ = -1;
  std::atomic<std::size_t> active_clients_{0};
  std::mutex client_mutex_;
  std::condition_variable client_condition_;
};

} // namespace psc

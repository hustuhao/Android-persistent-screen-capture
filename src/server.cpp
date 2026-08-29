// Copyright 2026 hustuhao
// SPDX-License-Identifier: Apache-2.0

#include "server.h"

#include "psc/protocol.h"

#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <future>
#include <limits>
#include <thread>
#include <utility>

#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/un.h>
#include <unistd.h>

namespace psc {
namespace {

bool readExact(int fd, void *destination, std::size_t size) {
  auto *output = static_cast<std::uint8_t *>(destination);
  std::size_t offset = 0;
  while (offset < size) {
    const ssize_t count = read(fd, output + offset, size - offset);
    if (count == 0)
      return false;
    if (count < 0) {
      if (errno == EINTR)
        continue;
      return false;
    }
    offset += static_cast<std::size_t>(count);
  }
  return true;
}

bool writeAll(int fd, const void *source, std::size_t size) {
  const auto *input = static_cast<const std::uint8_t *>(source);
  std::size_t offset = 0;
  while (offset < size) {
    const ssize_t count = write(fd, input + offset, size - offset);
    if (count < 0) {
      if (errno == EINTR)
        continue;
      return false;
    }
    if (count == 0)
      return false;
    offset += static_cast<std::size_t>(count);
  }
  return true;
}

class ClientCounter final {
public:
  ClientCounter(std::atomic<std::size_t> *counter,
                std::condition_variable *condition)
      : counter_(counter), condition_(condition) {}
  ~ClientCounter() {
    counter_->fetch_sub(1);
    condition_->notify_all();
  }

private:
  std::atomic<std::size_t> *counter_;
  std::condition_variable *condition_;
};

} // namespace

Server::Server(ServerOptions options, CaptureActor *actor)
    : options_(std::move(options)), actor_(actor) {}

Server::~Server() {
  if (listener_fd_ >= 0)
    close(listener_fd_);
  unlink(options_.socket_path.c_str());
}

bool Server::configureSocket(std::string *error) {
  sockaddr_un address{};
  if (options_.socket_path.empty() ||
      options_.socket_path.size() >= sizeof(address.sun_path)) {
    if (error != nullptr)
      *error = "socket path is empty or too long";
    return false;
  }

  listener_fd_ = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
  if (listener_fd_ < 0) {
    if (error != nullptr)
      *error = std::string("socket failed: ") + strerror(errno);
    return false;
  }

  unlink(options_.socket_path.c_str());
  address.sun_family = AF_UNIX;
  std::memcpy(address.sun_path, options_.socket_path.c_str(),
              options_.socket_path.size() + 1);
  if (bind(listener_fd_, reinterpret_cast<sockaddr *>(&address),
           sizeof(address)) != 0) {
    if (error != nullptr)
      *error = std::string("bind failed: ") + strerror(errno);
    return false;
  }

  const mode_t mode = options_.allowed_uid >= 0 ? 0660 : 0600;
  if (chmod(options_.socket_path.c_str(), mode) != 0) {
    if (error != nullptr)
      *error = std::string("chmod failed: ") + strerror(errno);
    return false;
  }
  if (options_.allowed_uid >= 0 &&
      chown(options_.socket_path.c_str(), options_.allowed_uid,
            options_.allowed_uid) != 0) {
    if (error != nullptr)
      *error = std::string("chown failed: ") + strerror(errno);
    return false;
  }
  if (listen(listener_fd_, static_cast<int>(options_.max_clients)) != 0) {
    if (error != nullptr)
      *error = std::string("listen failed: ") + strerror(errno);
    return false;
  }
  return true;
}

bool Server::run(std::string *error) {
  if (actor_ == nullptr) {
    if (error != nullptr)
      *error = "capture actor is null";
    return false;
  }
  if (!configureSocket(error))
    return false;

  std::fprintf(stderr, "persistent_screencap listening on %s (uid=%d)\n",
               options_.socket_path.c_str(), options_.allowed_uid);
  bool success = true;
  for (;;) {
    const int client_fd = accept4(listener_fd_, nullptr, nullptr, SOCK_CLOEXEC);
    if (client_fd < 0) {
      if (errno == EINTR)
        continue;
      if (error != nullptr)
        *error = std::string("accept failed: ") + strerror(errno);
      success = false;
      break;
    }
    if (active_clients_.load() >= options_.max_clients) {
      close(client_fd);
      continue;
    }
    active_clients_.fetch_add(1);
    try {
      std::thread(&Server::handleClient, this, client_fd).detach();
    } catch (...) {
      active_clients_.fetch_sub(1);
      client_condition_.notify_all();
      close(client_fd);
    }
  }
  std::unique_lock<std::mutex> lock(client_mutex_);
  client_condition_.wait(lock, [this] { return active_clients_.load() == 0; });
  return success;
}

bool Server::peerAllowed(int client_fd) const {
  if (options_.allowed_uid < 0)
    return true;
  ucred credentials{};
  socklen_t length = sizeof(credentials);
  if (getsockopt(client_fd, SOL_SOCKET, SO_PEERCRED, &credentials, &length) !=
      0) {
    return false;
  }
  return credentials.uid == 0 ||
         credentials.uid == static_cast<uid_t>(options_.allowed_uid);
}

void Server::handleClient(int client_fd) {
  ClientCounter counter(&active_clients_, &client_condition_);
  timeval timeout{options_.io_timeout_seconds, 0};
  setsockopt(client_fd, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof(timeout));
  setsockopt(client_fd, SOL_SOCKET, SO_SNDTIMEO, &timeout, sizeof(timeout));

  if (!peerAllowed(client_fd)) {
    Response response;
    response.status = Status::kPermissionDenied;
    response.error = "peer uid is not allowed";
    sendResponse(client_fd, response);
    close(client_fd);
    return;
  }

  std::uint8_t encoded_request[kRequestHeaderSize]{};
  Request request;
  std::string decode_error;
  if (!readExact(client_fd, encoded_request, sizeof(encoded_request)) ||
      !decodeRequest(encoded_request, sizeof(encoded_request), &request,
                     &decode_error)) {
    Response response;
    if (decode_error == "unsupported protocol version") {
      response.status = Status::kUnsupportedVersion;
    } else if (decode_error == "unsupported action") {
      response.status = Status::kUnsupportedAction;
    } else {
      response.status = Status::kInvalidRequest;
    }
    response.error =
        decode_error.empty() ? "failed to read request" : decode_error;
    sendResponse(client_fd, response);
    close(client_fd);
    return;
  }

  Response response;
  if (request.action == Action::kPing) {
    response.status = Status::kOk;
    response.action = Action::kPing;
    response.request_id = request.request_id;
  } else {
    auto future = actor_->submit(request.request_id);
    if (!future.has_value()) {
      response.status = Status::kBusy;
      response.action = Action::kCapture;
      response.request_id = request.request_id;
      response.error = "capture queue is full";
    } else {
      response = future->get();
    }
  }
  sendResponse(client_fd, response);
  close(client_fd);
}

bool Server::sendResponse(int client_fd, const Response &response) const {
  const std::vector<std::uint8_t> header = encodeResponseHeader(response);
  const std::size_t error_size = std::min(response.error.size(), kMaxErrorSize);
  return writeAll(client_fd, header.data(), header.size()) &&
         writeAll(client_fd, response.error.data(), error_size) &&
         writeAll(client_fd, response.payload.data(), response.payload.size());
}

} // namespace psc

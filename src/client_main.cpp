// Copyright 2026 hustuhao
// SPDX-License-Identifier: Apache-2.0

#include "psc/protocol.h"

#include <cerrno>
#include <cstdio>
#include <cstring>
#include <string>

#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

namespace {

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

} // namespace

int main(int argc, char **argv) {
  std::string socket_path = "/data/local/tmp/persistent_screencap.sock";
  psc::Action action = psc::Action::kCapture;
  for (int index = 1; index < argc; ++index) {
    const std::string argument = argv[index];
    if (argument == "--ping") {
      action = psc::Action::kPing;
    } else if (argument == "--socket" && index + 1 < argc) {
      socket_path = argv[++index];
    } else {
      std::fprintf(stderr, "usage: %s [--socket PATH] [--ping]\n", argv[0]);
      return 2;
    }
  }
  sockaddr_un address{};
  if (socket_path.size() >= sizeof(address.sun_path)) {
    std::fprintf(stderr, "socket path is too long\n");
    return 2;
  }

  const int socket_fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
  if (socket_fd < 0) {
    std::fprintf(stderr, "socket failed: %s\n", strerror(errno));
    return 1;
  }
  address.sun_family = AF_UNIX;
  std::memcpy(address.sun_path, socket_path.c_str(), socket_path.size() + 1);
  if (connect(socket_fd, reinterpret_cast<sockaddr *>(&address),
              sizeof(address)) != 0) {
    std::fprintf(stderr, "connect failed: %s\n", strerror(errno));
    close(socket_fd);
    return 1;
  }

  psc::Request request;
  request.action = action;
  request.request_id = static_cast<std::uint32_t>(getpid());
  const std::vector<std::uint8_t> encoded = psc::encodeRequest(request);
  if (!writeAll(socket_fd, encoded.data(), encoded.size())) {
    std::fprintf(stderr, "request write failed: %s\n", strerror(errno));
    close(socket_fd);
    return 1;
  }

  std::uint8_t buffer[64 * 1024];
  for (;;) {
    const ssize_t count = read(socket_fd, buffer, sizeof(buffer));
    if (count == 0)
      break;
    if (count < 0) {
      if (errno == EINTR)
        continue;
      std::fprintf(stderr, "response read failed: %s\n", strerror(errno));
      close(socket_fd);
      return 1;
    }
    if (!writeAll(STDOUT_FILENO, buffer, static_cast<std::size_t>(count))) {
      std::fprintf(stderr, "stdout write failed: %s\n", strerror(errno));
      close(socket_fd);
      return 1;
    }
  }
  close(socket_fd);
  return 0;
}

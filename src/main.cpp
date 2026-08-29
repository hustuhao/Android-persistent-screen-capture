// Copyright 2026 hustuhao
// SPDX-License-Identifier: Apache-2.0

#include "capture_actor.h"
#include "capture_backend.h"
#include "server.h"

#include <binder/ProcessState.h>

#include <cerrno>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <memory>
#include <string>
#include <utility>

namespace {

void usage(const char *program) {
  std::fprintf(stderr,
               "usage: %s [--socket PATH] [--uid UID] [--queue-size N] "
               "[--max-clients N] [--timeout-seconds N]\n",
               program);
}

bool parseInt(const char *value, int minimum, int maximum, int *output) {
  if (value == nullptr || output == nullptr)
    return false;
  errno = 0;
  char *end = nullptr;
  const long parsed = std::strtol(value, &end, 10);
  if (errno != 0 || end == value || *end != '\0' || parsed < minimum ||
      parsed > maximum) {
    return false;
  }
  *output = static_cast<int>(parsed);
  return true;
}

} // namespace

int main(int argc, char **argv) {
  psc::ServerOptions options;
  std::size_t queue_size = 16;

  for (int index = 1; index < argc; ++index) {
    const std::string argument = argv[index];
    if (argument == "--help" || argument == "-h") {
      usage(argv[0]);
      return 0;
    }
    if (index + 1 >= argc) {
      usage(argv[0]);
      return 2;
    }
    const char *value = argv[++index];
    int parsed = 0;
    if (argument == "--socket") {
      options.socket_path = value;
    } else if (argument == "--uid" &&
               parseInt(value, 0, std::numeric_limits<int>::max(), &parsed)) {
      options.allowed_uid = parsed;
    } else if (argument == "--queue-size" &&
               parseInt(value, 1, 1024, &parsed)) {
      queue_size = static_cast<std::size_t>(parsed);
    } else if (argument == "--max-clients" &&
               parseInt(value, 1, 1024, &parsed)) {
      options.max_clients = static_cast<std::size_t>(parsed);
    } else if (argument == "--timeout-seconds" &&
               parseInt(value, 1, 300, &parsed)) {
      options.io_timeout_seconds = parsed;
    } else {
      std::fprintf(stderr, "invalid argument: %s %s\n", argument.c_str(),
                   value);
      usage(argv[0]);
      return 2;
    }
  }

  std::signal(SIGPIPE, SIG_IGN);
  android::ProcessState::self()->setThreadPoolMaxThreadCount(0);
  android::ProcessState::self()->startThreadPool();

  std::string error;
  std::unique_ptr<psc::CaptureBackend> backend =
      psc::createAndroid12SurfaceCaptureBackend(&error);
  if (backend == nullptr) {
    std::fprintf(stderr, "capture backend initialization failed: %s\n",
                 error.c_str());
    return 1;
  }

  psc::CaptureActor actor(std::move(backend), queue_size);
  psc::Server server(std::move(options), &actor);
  if (!server.run(&error)) {
    std::fprintf(stderr, "server failed: %s\n", error.c_str());
    return 1;
  }
  return 0;
}

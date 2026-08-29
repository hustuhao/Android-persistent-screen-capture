// Copyright 2026 hustuhao
// SPDX-License-Identifier: Apache-2.0

#include "capture_actor.h"
#include "capture_backend.h"
#include "server.h"

#include <android/hardware_buffer.h>
#include <android/hardware_buffer_jni.h>
#include <jni.h>

#include <cerrno>
#include <chrono>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace {

using Clock = std::chrono::steady_clock;

std::uint64_t elapsedNs(Clock::time_point start, Clock::time_point end) {
  return static_cast<std::uint64_t>(
      std::chrono::duration_cast<std::chrono::nanoseconds>(end - start)
          .count());
}

std::string boundedError(std::string value) {
  if (value.size() <= psc::kMaxErrorSize)
    return value;
  constexpr const char kSuffix[] = "\n... [truncated]";
  const std::size_t byte_limit = psc::kMaxErrorSize - sizeof(kSuffix) + 1;
  std::size_t cursor = 0;
  std::size_t valid_end = 0;
  while (cursor < value.size() && cursor < byte_limit) {
    const auto first = static_cast<unsigned char>(value[cursor]);
    std::size_t width = 1;
    if ((first & 0x80U) == 0U) {
      width = 1;
    } else if ((first & 0xE0U) == 0xC0U) {
      width = 2;
    } else if ((first & 0xF0U) == 0xE0U) {
      width = 3;
    } else if ((first & 0xF8U) == 0xF0U) {
      width = 4;
    }
    if (cursor + width > byte_limit || cursor + width > value.size())
      break;
    valid_end = cursor + width;
    cursor += width;
  }
  value.resize(valid_end);
  value.append(kSuffix);
  return value;
}

void appendUtf8(std::string &output, std::uint32_t codepoint) {
  if (codepoint <= 0x7FU) {
    output.push_back(static_cast<char>(codepoint));
  } else if (codepoint <= 0x7FFU) {
    output.push_back(static_cast<char>(0xC0U | (codepoint >> 6U)));
    output.push_back(static_cast<char>(0x80U | (codepoint & 0x3FU)));
  } else if (codepoint <= 0xFFFFU) {
    output.push_back(static_cast<char>(0xE0U | (codepoint >> 12U)));
    output.push_back(static_cast<char>(0x80U | ((codepoint >> 6U) & 0x3FU)));
    output.push_back(static_cast<char>(0x80U | (codepoint & 0x3FU)));
  } else {
    output.push_back(static_cast<char>(0xF0U | (codepoint >> 18U)));
    output.push_back(static_cast<char>(0x80U | ((codepoint >> 12U) & 0x3FU)));
    output.push_back(static_cast<char>(0x80U | ((codepoint >> 6U) & 0x3FU)));
    output.push_back(static_cast<char>(0x80U | (codepoint & 0x3FU)));
  }
}

std::string javaStringToUtf8(JNIEnv *env, jstring value) {
  if (value == nullptr)
    return {};
  const jsize length = env->GetStringLength(value);
  const jchar *utf16 = env->GetStringChars(value, nullptr);
  if (utf16 == nullptr) {
    if (env->ExceptionCheck())
      env->ExceptionClear();
    return {};
  }
  std::string result;
  result.reserve(static_cast<std::size_t>(length) * 3U);
  for (jsize index = 0; index < length; ++index) {
    std::uint32_t codepoint = utf16[index];
    if (codepoint >= 0xD800U && codepoint <= 0xDBFFU &&
        index + 1 < length) {
      const std::uint32_t low = utf16[index + 1];
      if (low >= 0xDC00U && low <= 0xDFFFU) {
        codepoint = 0x10000U + ((codepoint - 0xD800U) << 10U) +
                    (low - 0xDC00U);
        ++index;
      } else {
        codepoint = 0xFFFDU;
      }
    } else if (codepoint >= 0xD800U && codepoint <= 0xDFFFU) {
      codepoint = 0xFFFDU;
    }
    appendUtf8(result, codepoint);
  }
  env->ReleaseStringChars(value, utf16);
  return result;
}

std::string consumeJavaException(JNIEnv *env, const char *operation) {
  jthrowable throwable = env->ExceptionOccurred();
  env->ExceptionClear();
  if (throwable == nullptr)
    return std::string(operation) + " threw an unavailable Java exception";

  std::string stack;
  jclass log_class = env->FindClass("android/util/Log");
  if (log_class != nullptr) {
    jmethodID stack_method = env->GetStaticMethodID(
        log_class, "getStackTraceString",
        "(Ljava/lang/Throwable;)Ljava/lang/String;");
    if (stack_method != nullptr) {
      auto stack_string = static_cast<jstring>(
          env->CallStaticObjectMethod(log_class, stack_method, throwable));
      if (!env->ExceptionCheck())
        stack = javaStringToUtf8(env, stack_string);
      else
        env->ExceptionClear();
      if (stack_string != nullptr)
        env->DeleteLocalRef(stack_string);
    } else if (env->ExceptionCheck()) {
      env->ExceptionClear();
    }
    env->DeleteLocalRef(log_class);
  } else if (env->ExceptionCheck()) {
    env->ExceptionClear();
  }

  if (stack.empty()) {
    jclass throwable_class = env->FindClass("java/lang/Throwable");
    if (throwable_class != nullptr) {
      jmethodID to_string = env->GetMethodID(
          throwable_class, "toString", "()Ljava/lang/String;");
      if (to_string != nullptr) {
        auto text = static_cast<jstring>(
            env->CallObjectMethod(throwable, to_string));
        if (!env->ExceptionCheck())
          stack = javaStringToUtf8(env, text);
        else
          env->ExceptionClear();
        if (text != nullptr)
          env->DeleteLocalRef(text);
      } else if (env->ExceptionCheck()) {
        env->ExceptionClear();
      }
      env->DeleteLocalRef(throwable_class);
    } else if (env->ExceptionCheck()) {
      env->ExceptionClear();
    }
  }
  env->DeleteLocalRef(throwable);

  if (stack.empty())
    stack = "Java exception detail unavailable";
  std::fprintf(stderr, "%s failed:\n%s\n", operation, stack.c_str());
  return boundedError(std::string(operation) + " failed:\n" + stack);
}

psc::Response failure(std::uint32_t request_id, std::string error,
                      Clock::time_point total_start,
                      std::uint64_t capture_ns = 0) {
  psc::Response response;
  response.status = psc::Status::kCaptureFailed;
  response.action = psc::Action::kCapture;
  response.request_id = request_id;
  response.capture_ns = capture_ns;
  response.total_ns = elapsedNs(total_start, Clock::now());
  response.error = boundedError(std::move(error));
  return response;
}

class ScopedEnv final {
public:
  explicit ScopedEnv(JavaVM *vm) : vm_(vm) {
    if (vm_->GetEnv(reinterpret_cast<void **>(&env_), JNI_VERSION_1_6) ==
        JNI_EDETACHED) {
      attached_ = vm_->AttachCurrentThread(&env_, nullptr) == JNI_OK;
    }
  }

  ~ScopedEnv() {
    if (attached_)
      vm_->DetachCurrentThread();
  }

  JNIEnv *get() const { return env_; }

private:
  JavaVM *vm_;
  JNIEnv *env_ = nullptr;
  bool attached_ = false;
};

class HardwareBufferLock final {
public:
  explicit HardwareBufferLock(AHardwareBuffer *buffer) : buffer_(buffer) {}
  ~HardwareBufferLock() {
    if (locked_)
      AHardwareBuffer_unlock(buffer_, nullptr);
  }

  int lock(void **pixels) {
    const int status = AHardwareBuffer_lock(
        buffer_, AHARDWAREBUFFER_USAGE_CPU_READ_OFTEN, -1, nullptr, pixels);
    locked_ = status == 0;
    return status;
  }

  int unlock() {
    if (!locked_)
      return 0;
    const int status = AHardwareBuffer_unlock(buffer_, nullptr);
    if (status == 0)
      locked_ = false;
    return status;
  }

private:
  AHardwareBuffer *buffer_;
  bool locked_ = false;
};

class AppProcessCaptureBackend final : public psc::CaptureBackend {
public:
  AppProcessCaptureBackend(JavaVM *vm, JNIEnv *env, jclass entry_class)
      : vm_(vm),
        entry_class_(static_cast<jclass>(env->NewGlobalRef(entry_class))) {
    capture_method_ = env->GetStaticMethodID(
        entry_class_, "captureHardwareBuffer", "()Ljava/lang/Object;");
    jclass local_buffer_class =
        env->FindClass("android/hardware/HardwareBuffer");
    buffer_class_ = static_cast<jclass>(env->NewGlobalRef(local_buffer_class));
    close_method_ = env->GetMethodID(buffer_class_, "close", "()V");
    env->DeleteLocalRef(local_buffer_class);
  }

  ~AppProcessCaptureBackend() override {
    ScopedEnv scoped(vm_);
    if (JNIEnv *env = scoped.get(); env != nullptr) {
      env->DeleteGlobalRef(entry_class_);
      env->DeleteGlobalRef(buffer_class_);
    }
  }

  bool valid() const {
    return entry_class_ != nullptr && buffer_class_ != nullptr &&
           capture_method_ != nullptr && close_method_ != nullptr;
  }

  psc::Response capture(std::uint32_t request_id) override {
    psc::Response response;
    response.action = psc::Action::kCapture;
    response.request_id = request_id;
    const auto total_start = Clock::now();

    ScopedEnv scoped(vm_);
    JNIEnv *env = scoped.get();
    if (env == nullptr)
      return failure(request_id, "failed to attach capture worker to JVM",
                     total_start);

    const auto capture_start = Clock::now();
    jobject java_buffer =
        env->CallStaticObjectMethod(entry_class_, capture_method_);
    const auto capture_end = Clock::now();
    response.capture_ns = elapsedNs(capture_start, capture_end);
    if (env->ExceptionCheck()) {
      return failure(request_id,
                     consumeJavaException(env, "SurfaceControl capture"),
                     total_start, response.capture_ns);
    }
    if (java_buffer == nullptr)
      return failure(request_id, "SurfaceControl returned no HardwareBuffer",
                     total_start, response.capture_ns);

    AHardwareBuffer *buffer =
        AHardwareBuffer_fromHardwareBuffer(env, java_buffer);
    if (buffer == nullptr) {
      env->DeleteLocalRef(java_buffer);
      return failure(request_id, "failed to unwrap HardwareBuffer", total_start,
                     response.capture_ns);
    }

    AHardwareBuffer_Desc description{};
    AHardwareBuffer_describe(buffer, &description);
    if (description.width == 0 || description.height == 0 ||
        description.stride < description.width || description.layers != 1 ||
        (description.format != AHARDWAREBUFFER_FORMAT_R8G8B8A8_UNORM &&
         description.format != AHARDWAREBUFFER_FORMAT_R8G8B8X8_UNORM)) {
      env->CallVoidMethod(java_buffer, close_method_);
      env->DeleteLocalRef(java_buffer);
      return failure(request_id,
                     "unsupported HardwareBuffer geometry or format",
                     total_start, response.capture_ns);
    }

    const std::size_t row_size =
        static_cast<std::size_t>(description.width) * 4U;
    if (description.height > psc::kMaxPayloadSize / row_size) {
      env->CallVoidMethod(java_buffer, close_method_);
      env->DeleteLocalRef(java_buffer);
      return failure(request_id, "frame exceeds PSC1 payload limit",
                     total_start, response.capture_ns);
    }

    const auto copy_start = Clock::now();
    int unlock_status = 0;
    {
      void *pixels = nullptr;
      HardwareBufferLock lock(buffer);
      const int lock_status = lock.lock(&pixels);
      if (lock_status != 0 || pixels == nullptr) {
        env->CallVoidMethod(java_buffer, close_method_);
        env->DeleteLocalRef(java_buffer);
        return failure(request_id,
                       "AHardwareBuffer_lock failed: " +
                           std::to_string(lock_status),
                       total_start, response.capture_ns);
      }

      const std::size_t frame_size = row_size * description.height;
      const std::size_t source_stride =
          static_cast<std::size_t>(description.stride) * 4U;
      response.payload.resize(frame_size);
      const auto *source = static_cast<const std::uint8_t *>(pixels);
      for (std::uint32_t row = 0; row < description.height; ++row) {
        std::memcpy(
            response.payload.data() + static_cast<std::size_t>(row) * row_size,
            source + static_cast<std::size_t>(row) * source_stride, row_size);
      }
      unlock_status = lock.unlock();
    }
    if (unlock_status != 0) {
      env->CallVoidMethod(java_buffer, close_method_);
      env->DeleteLocalRef(java_buffer);
      return failure(request_id,
                     "AHardwareBuffer_unlock failed: " +
                         std::to_string(unlock_status),
                     total_start, response.capture_ns);
    }

    env->CallVoidMethod(java_buffer, close_method_);
    env->DeleteLocalRef(java_buffer);
    if (env->ExceptionCheck()) {
      return failure(request_id,
                     consumeJavaException(env, "HardwareBuffer close"),
                     total_start, response.capture_ns);
    }
    const auto copy_end = Clock::now();

    response.status = psc::Status::kOk;
    response.width = description.width;
    response.height = description.height;
    response.stride_pixels = description.width;
    response.pixel_format = description.format;
    response.dataspace = 0;
    response.copy_ns = elapsedNs(copy_start, copy_end);
    response.total_ns = elapsedNs(total_start, copy_end);
    return response;
  }

private:
  JavaVM *vm_;
  jclass entry_class_ = nullptr;
  jclass buffer_class_ = nullptr;
  jmethodID capture_method_ = nullptr;
  jmethodID close_method_ = nullptr;
};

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

void usage() {
  std::fprintf(stderr,
               "usage: PersistentScreenCapture [--socket PATH] [--uid UID] "
               "[--queue-size N] [--max-clients N] [--timeout-seconds N]\n");
}

std::vector<std::string> readArguments(JNIEnv *env, jobjectArray arguments) {
  std::vector<std::string> result;
  const jsize count = env->GetArrayLength(arguments);
  result.reserve(static_cast<std::size_t>(count));
  for (jsize index = 0; index < count; ++index) {
    auto value =
        static_cast<jstring>(env->GetObjectArrayElement(arguments, index));
    const char *utf = env->GetStringUTFChars(value, nullptr);
    result.emplace_back(utf == nullptr ? "" : utf);
    if (utf != nullptr)
      env->ReleaseStringUTFChars(value, utf);
    env->DeleteLocalRef(value);
  }
  return result;
}

int runServer(JavaVM *vm, JNIEnv *env, jclass entry_class,
              const std::vector<std::string> &arguments) {
  psc::ServerOptions options;
  std::size_t queue_size = 16;
  for (std::size_t index = 0; index < arguments.size(); ++index) {
    const std::string &argument = arguments[index];
    if (argument == "--help" || argument == "-h") {
      usage();
      return 0;
    }
    if (index + 1 >= arguments.size()) {
      usage();
      return 2;
    }
    const char *value = arguments[++index].c_str();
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
      usage();
      return 2;
    }
  }

  auto backend =
      std::make_unique<AppProcessCaptureBackend>(vm, env, entry_class);
  if (!backend->valid()) {
    std::fprintf(stderr, "failed to initialize app_process capture backend\n");
    return 1;
  }
  std::signal(SIGPIPE, SIG_IGN);
  psc::CaptureActor actor(std::move(backend), queue_size);
  psc::Server server(std::move(options), &actor);
  std::string error;
  if (!server.run(&error)) {
    std::fprintf(stderr, "server failed: %s\n", error.c_str());
    return 1;
  }
  return 0;
}

} // namespace

extern "C" JNIEXPORT jint JNICALL
Java_io_github_hustuhao_psc_PersistentScreenCapture_nativeRun(
    JNIEnv *env, jclass entry_class, jobjectArray arguments) {
  JavaVM *vm = nullptr;
  if (env->GetJavaVM(&vm) != JNI_OK || vm == nullptr)
    return 1;
  return runServer(vm, env, entry_class, readArguments(env, arguments));
}

// Copyright 2026 hustuhao
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include "psc/protocol.h"

#include <memory>
#include <string>

namespace psc {

class CaptureBackend {
public:
  virtual ~CaptureBackend() = default;
  virtual Response capture(std::uint32_t request_id) = 0;
};

std::unique_ptr<CaptureBackend>
createAndroid12SurfaceCaptureBackend(std::string *error);

} // namespace psc

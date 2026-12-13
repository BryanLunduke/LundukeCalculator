// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 LCOS <lcos@lunduke.com>

#pragma once

#include <stdexcept>
#include <string>

namespace lc {

struct Fail : std::runtime_error {
  bool incomplete;
  Fail(const std::string& message, bool inc = false)
      : std::runtime_error(message), incomplete(inc) {}
};

}  // namespace lc

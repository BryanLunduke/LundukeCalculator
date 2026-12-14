// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 LCOS <lcos@lunduke.com>

#pragma once

#include <stdexcept>
#include <string>

namespace lc {

struct Fail : std::runtime_error {
  bool incomplete;
  int begin;
  int end;
  Fail(const std::string& message, bool inc = false, int b = -1, int e = -1)
      : std::runtime_error(message), incomplete(inc), begin(b), end(e) {}
};

}  // namespace lc

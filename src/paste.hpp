// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 LCOS <lcos@lunduke.com>

#pragma once

#include <string>
#include <vector>

namespace lc {

// Currency marks are removed. Grouping is rewritten only when it cannot be
// read two ways. A column is two or more lines that are each one number.
struct SmartPaste {
  bool single = false;
  bool column = false;
  std::string text;
  std::vector<std::string> numbers;
};

SmartPaste interpret_paste(const std::string& raw);

}  // namespace lc

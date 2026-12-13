// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 LCOS <lcos@lunduke.com>

#pragma once

#include "eval.hpp"

#include <string>
#include <vector>

namespace lc {

struct TapeLine {
  std::string input;
  Value result;
  std::string error;
};

class Tape {
 public:
  std::vector<TapeLine> lines;
  Environment env;

  void clear();
  void add_line(const std::string& input);
  void set_line(int index, const std::string& input);
  void remove_line(int index);
  void recalculate(const Engine& engine, const Options& opt);

  std::string serialize() const;
  void deserialize(const std::string& text);
};

}  // namespace lc

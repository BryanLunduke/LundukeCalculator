// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 LCOS <lcos@lunduke.com>

#pragma once

#include "options.hpp"

#include <string>

namespace lc {

struct Settings {
  int digits = 20;
  bool fraction = false;
  bool degrees = true;
  int faceplate = 0;
  bool show_toolbar = true;
  int width = 800;
  int height = 600;
  int paned = 330;
  int word_bits = 64;
  bool word_signed = false;
  int prog_base = 10;

  Options options() const;
  void load();
  void save() const;
};

std::string config_directory();
std::string data_directory();
std::string settings_path();
std::string tape_path();
void ensure_directories();

}  // namespace lc

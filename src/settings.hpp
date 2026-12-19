// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 LCOS <lcos@lunduke.com>

#pragma once

#include "options.hpp"

#include <string>
#include <vector>

namespace lc {

struct Settings {
  int digits = 20;
  bool fraction = false;
  bool degrees = true;
  int faceplate = 0;
  // Hardware look: 0 Classic Dark, 1 Braun Light, 2 Backlit Amber.
  // Missing or invalid values stay on Classic Dark.
  int theme = 0;
  // Width of the calculator face. The paper tape is extra, added when shown.
  int width = 480;
  int height = 600;
  int paned = 320;
  int paned_basic = 320;
  int paned_sci = 360;
  int paned_prog = 280;
  bool show_bits = false;
  int word_bits = 64;
  bool word_signed = false;
  int prog_base = 10;
  bool group_digits = true;
  // Off until the user chooses View > Paper Tape. A missing key stays off.
  bool show_tape = false;
  int dpi = 96;
  int em_px = 16;
  std::vector<std::string> recent;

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

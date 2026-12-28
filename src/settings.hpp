// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 LCOS <lcos@lunduke.com>

#pragma once

#include "options.hpp"

#include <string>
#include <vector>

namespace lc {

enum class Mode : int {
  Basic = 0,
  Scientific = 1,
  Programmer = 2,
  Rpn = 3,
  ProgrammerRpn = 4,
};

inline int mode_index(Mode mode) { return static_cast<int>(mode); }

inline bool programmer_face(int faceplate) { return faceplate == 2 || faceplate == 4; }

struct Settings {
  int digits = 20;
  bool fraction = false;
  bool degrees = true;
  int faceplate = 0;
  // RPN face: classic 4-level stack unless unlimited is on.
  bool rpn_unlimited = false;
  // 0 Normal, 1 FIX, 2 SCI, 3 ENG.
  int rpn_format = 0;
  int rpn_places = 4;
  int paned_rpn = 320;
  int paned_prog_rpn = 280;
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

// Programmer keypad needs about 500 px. Other faces stay at the 420 px floor.
int face_min_width(int faceplate);
// Tape is at least 240 px. Programmer plus the tape therefore needs 740 px.
int window_min_width(int faceplate, bool show_tape);
// Remember the live tape split on the face that is showing.
void remember_tape_split(Settings& settings, int tape_w);

std::string config_directory();
std::string data_directory();
std::string settings_path();
std::string tape_path();
void ensure_directories();

}  // namespace lc

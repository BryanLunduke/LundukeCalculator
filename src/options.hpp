// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 LCOS <lcos@lunduke.com>

#pragma once

namespace lc {

// Knobs shared by the evaluator, the tape, and (later) a grapher or RPN face.
// Graphing can re-evaluate one expression with x bound. RPN can call the same
// arithmetic on a stack. A financial face can reuse the exact Value type.
struct Options {
  int digits = 20;
  bool fraction = false;
  bool degrees = true;
  int word_bits = 64;
  bool word_signed = false;
  // 0 means "use the local civil date".
  int today_y = 0;
  int today_m = 0;
  int today_d = 0;
  long max_bits = 2000000;
  int max_factorial = 10000;
  bool bare_hex = false;
};

}  // namespace lc

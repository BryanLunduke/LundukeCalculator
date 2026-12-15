// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 LCOS <lcos@lunduke.com>

#pragma once

#include <atomic>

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
  // Programmer face: integer results wrap to word_bits, and input_base
  // (2, 8, 10, or 16) decides how unprefixed digits are read.
  bool programmer = false;
  int input_base = 10;
  // Typography: px is an inch divided by dpi, and em is em_pixels of those.
  int typography_dpi = 96;
  int em_pixels = 16;
  // Set by the background evaluator. A null pointer means "run to completion".
  std::atomic<bool>* cancel = nullptr;
  // When non-zero, real steps use this significand width instead of the
  // width implied by `digits`. Trig sets it to re-evaluate an argument whose
  // magnitude does not fit in the display precision. The ceiling is 262144
  // bits (kMaxTrigBits in eval.cpp); a larger angle is an error.
  long eval_prec = 0;
};

}  // namespace lc

// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 LCOS <lcos@lunduke.com>

#include "eval.hpp"

#include <cstdint>
#include <iostream>
#include <string>

namespace {

std::uint32_t next_rand(std::uint32_t& state) {
  state = state * 1664525u + 1013904223u;
  return state;
}

std::string random_expr(std::uint32_t& state) {
  static const char* kPieces[] = {
      "1", "0", "2", "10", "0.1", "1/3", "(", ")", "+", "-", "*", "/", "^",
      "%", "!", " ft", " in", " cm", " s", "pi", "sin", "cos", "off", " of ",
      "ans", "sum above", "sqrt", "0x10", " ", "// note"};
  const int n = 1 + static_cast<int>(next_rand(state) % 8);
  std::string out;
  for (int i = 0; i < n; ++i) {
    out += kPieces[next_rand(state) % (sizeof(kPieces) / sizeof(kPieces[0]))];
  }
  return out;
}

}  // namespace

int main() {
  lc::Engine engine;
  lc::Options opt;
  std::string sum;
  sum.reserve(80000);
  for (int i = 0; i < 19999; ++i) sum += "1+";
  sum += "1";
  lc::Environment sum_env;
  lc::EvalOutput summed = engine.evaluate(sum, sum_env, opt);
  if (!summed.value.ok() || summed.value.format(false, 12) != "20000") {
    std::cerr << "fuzz 20000-term sum failed: "
              << (summed.value.ok() ? summed.value.format(false, 12) : summed.value.error()) << "\n";
    return 1;
  }
  std::uint32_t state = 0x1c0u;
  const int rounds = 2000;
  for (int i = 0; i < rounds; ++i) {
    lc::Environment env;
    const std::string expr = random_expr(state);
    try {
      lc::EvalOutput out = engine.evaluate(expr, env, opt);
      if (out.value.ok()) out.value.format(false, 12);
      else (void)out.value.error();
    } catch (const std::exception& ex) {
      std::cerr << "fuzz escaped on [" << expr << "]: " << ex.what() << "\n";
      return 1;
    }
  }
  std::cout << rounds << " fuzz expressions stayed inside the evaluator\n";
  return 0;
}

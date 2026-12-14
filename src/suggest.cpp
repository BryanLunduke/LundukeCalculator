// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 LCOS <lcos@lunduke.com>

#include "suggest.hpp"

#include "text.hpp"
#include "units.hpp"

#include <cstdlib>
#include <vector>

namespace lc {

namespace {

int edit_distance(const std::string& a, const std::string& b, int cap) {
  const int n = static_cast<int>(a.size());
  const int m = static_cast<int>(b.size());
  if (std::abs(n - m) > cap) return cap + 1;
  std::vector<int> prev(static_cast<std::size_t>(m + 1));
  std::vector<int> cur(static_cast<std::size_t>(m + 1));
  for (int j = 0; j <= m; ++j) prev[static_cast<std::size_t>(j)] = j;
  for (int i = 1; i <= n; ++i) {
    cur[0] = i;
    int row_best = cur[0];
    for (int j = 1; j <= m; ++j) {
      const int cost = a[static_cast<std::size_t>(i - 1)] == b[static_cast<std::size_t>(j - 1)] ? 0 : 1;
      int v = prev[static_cast<std::size_t>(j)] + 1;
      if (cur[static_cast<std::size_t>(j - 1)] + 1 < v) v = cur[static_cast<std::size_t>(j - 1)] + 1;
      if (prev[static_cast<std::size_t>(j - 1)] + cost < v) v = prev[static_cast<std::size_t>(j - 1)] + cost;
      cur[static_cast<std::size_t>(j)] = v;
      if (v < row_best) row_best = v;
    }
    if (row_best > cap) return cap + 1;
    prev.swap(cur);
  }
  return prev[static_cast<std::size_t>(m)];
}

const std::vector<std::string>& fixed_words() {
  static const std::vector<std::string> words = {
      "pi", "e", "phi", "ans", "today", "tomorrow", "yesterday",
      "sin", "cos", "tan", "asin", "acos", "atan", "atan2",
      "sinh", "cosh", "tanh", "ln", "log", "log10", "log2", "exp",
      "sqrt", "cbrt", "abs", "floor", "ceil", "round", "fact", "factorial",
      "gcd", "lcm", "min", "max", "pow", "mod", "not", "and", "or", "xor",
      "shl", "shr", "sum", "average", "total", "above", "off", "split", "tip"};
  return words;
}

std::string quoted_token(const std::string& message) {
  const auto a = message.find('\'');
  if (a == std::string::npos) return "";
  const auto b = message.find('\'', a + 1);
  if (b == std::string::npos || b == a + 1) return "";
  return message.substr(a + 1, b - a - 1);
}

}  // namespace

std::string suggest_token(const std::string& token, const Environment& env) {
  if (token.empty() || token.size() > 40) return "";
  const std::string low = lower_ascii(token);
  const int cap = low.size() <= 2 ? 1 : low.size() <= 8 ? 2 : 3;
  std::string best;
  int best_d = cap + 1;
  auto consider = [&](const std::string& cand) {
    if (cand.empty()) return;
    const std::string cl = lower_ascii(cand);
    if (cl == low) return;
    const int d = edit_distance(low, cl, cap);
    if (d > cap) return;
    const bool prefix = cl.size() >= low.size() && cl.compare(0, low.size(), low) == 0;
    const bool best_prefix = !best.empty() && lower_ascii(best).compare(0, low.size(), low) == 0;
    const bool better = d < best_d || (d == best_d && prefix && !best_prefix) ||
                        (d == best_d && prefix == best_prefix &&
                         (best.empty() || cl.size() < best.size() ||
                          (cl.size() == best.size() && cl < lower_ascii(best))));
    if (better) {
      best_d = d;
      best = cand;
    }
  };
  for (const std::string& name : all_unit_names()) consider(name);
  for (const std::string& name : all_ingredient_names()) consider(name);
  for (const std::string& name : fixed_words()) consider(name);
  for (const auto& kv : env.vars) consider(kv.first);
  return best;
}

void decorate_error(EvalOutput& out, const Environment& env) {
  if (out.value.ok() || out.suggestion.size() > 0) return;
  const std::string token = quoted_token(out.value.error());
  if (token.empty()) return;
  out.suggestion = suggest_token(token, env);
}

}  // namespace lc

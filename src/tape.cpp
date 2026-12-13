// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 LCOS <lcos@lunduke.com>

#include "tape.hpp"

#include "text.hpp"

#include <sstream>

namespace lc {

void Tape::clear() {
  lines.clear();
  env = Environment{};
}

void Tape::add_line(const std::string& input) {
  TapeLine line;
  line.input = input;
  lines.push_back(std::move(line));
}

void Tape::set_line(int index, const std::string& input) {
  if (index < 0 || index >= static_cast<int>(lines.size())) {
    return;
  }
  lines[static_cast<std::size_t>(index)].input = input;
}

void Tape::remove_line(int index) {
  if (index < 0 || index >= static_cast<int>(lines.size())) {
    return;
  }
  lines.erase(lines.begin() + index);
}

void Tape::recalculate(const Engine& engine, const Options& opt) {
  env = Environment{};
  for (TapeLine& line : lines) {
    EvalOutput out = engine.evaluate(line.input, env, opt);
    if (out.incomplete && !out.value.ok()) {
      line.result = out.value.ok() ? out.value : Value::error(
          out.value.error().empty() ? "Incomplete expression" : out.value.error());
      line.error = line.result.error();
      continue;
    }
    line.result = out.value;
    if (!out.value.ok()) {
      line.error = out.value.error().empty() ? "Can't evaluate that" : out.value.error();
      continue;
    }
    line.error.clear();
    env.ans = out.value;
    env.has_ans = true;
  }
}

std::string Tape::serialize() const {
  std::ostringstream os;
  os << "# lunduke-calculator tape 1\n";
  for (const TapeLine& line : lines) {
    os << line.input << "\n";
  }
  return os.str();
}

void Tape::deserialize(const std::string& text) {
  lines.clear();
  std::istringstream in(text);
  std::string line;
  while (std::getline(in, line)) {
    if (!line.empty() && line.back() == '\r') {
      line.pop_back();
    }
    const std::string trimmed = trim_copy(line);
    if (trimmed.empty() || trimmed[0] == '#') {
      continue;
    }
    add_line(line);
  }
}

}  // namespace lc

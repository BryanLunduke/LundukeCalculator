// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 LCOS <lcos@lunduke.com>

#include "editops.hpp"

#include "text.hpp"

namespace lc {

bool power_needs_wrap(const std::string& text) {
  const std::string s = trim_copy(text);
  int depth = 0;
  for (int i = 0; i < static_cast<int>(s.size()); ++i) {
    const char c = s[static_cast<std::size_t>(i)];
    if (c == '(') {
      ++depth;
      continue;
    }
    if (c == ')' && depth > 0) {
      --depth;
      continue;
    }
    if (depth != 0) continue;
    if (c == '+' || c == '*' || c == '/' || c == '^' || c == '<' || c == '>' || c == ' ' || c == '\t') {
      return true;
    }
    // A leading minus is unary: -3 squared is (-3)^2, not -3^2.
    if (c == '-') return true;
  }
  return false;
}

bool incomplete_operand(const std::string& text) {
  const std::string s = trim_copy(text);
  if (s.empty() || s == "+" || s == "-" || s == "*" || s == "/" || s == "^" || s == "(") return true;
  const std::string low = lower_ascii(s);
  static const char* kWords[] = {"and", "or", "xor", "shl", "shr", "mod", "not", nullptr};
  for (int i = 0; kWords[i]; ++i) {
    const std::string word(kWords[i]);
    if (low == word) return true;
    if (low.size() > word.size() && low.compare(low.size() - word.size(), word.size(), word) == 0) {
      const char before = low[low.size() - word.size() - 1];
      if (before == ' ' || before == '\t') return true;
    }
  }
  if (s.size() >= 2) {
    const std::string tail = s.substr(s.size() - 2);
    if (tail == "<<" || tail == ">>") return true;
  }
  const char last = s.back();
  return last == '+' || last == '*' || last == '/' || last == '^' || last == '(' || last == '<' || last == '>' ||
         last == '-';
}

std::string continue_operator_text(const std::string& text) {
  const std::string raw = trim_copy(text);
  if (raw == "+" || raw == "-" || raw == "*" || raw == "/" || raw == "^" || raw == "<<" || raw == ">>") {
    return raw;
  }
  const std::string low = lower_ascii(raw);
  if (low == "and") return "AND ";
  if (low == "or") return "OR ";
  if (low == "xor") return "XOR ";
  if (low == "shl") return "shl ";
  if (low == "shr") return "shr ";
  if (low == "mod") return "mod ";
  return {};
}

bool ans_operator_prefix(const std::string& typed) {
  const std::string low = lower_ascii(trim_copy(typed));
  if (low.empty()) return true;
  static const char* kOps[] = {"<<", ">>", "and", "or", "xor", "shl", "shr", "mod", "not", "!", nullptr};
  for (int i = 0; kOps[i]; ++i) {
    const std::string op(kOps[i]);
    if (op.size() >= low.size() && op.compare(0, low.size(), low) == 0) return true;
  }
  return false;
}

std::string complete_ans_operator(const std::string& typed) {
  const std::string raw = trim_copy(typed);
  const std::string low = lower_ascii(raw);
  if (low == "<<") return "ans <<";
  if (low == ">>") return "ans >>";
  if (low == "and") return "ans AND ";
  if (low == "or") return "ans OR ";
  if (low == "xor") return "ans XOR ";
  if (low == "shl") return "ans shl ";
  if (low == "shr") return "ans shr ";
  if (low == "mod") return "ans mod ";
  if (low == "not") return "NOT ans";
  if (raw == "!") return "ans!";
  return {};
}

std::string complete_typed_ans_operator(const std::string& typed) {
  const std::string low = lower_ascii(trim_copy(typed));
  // NOT is a prefix operator. Completing it to "NOT ans" as soon as the
  // third letter lands would turn a typed "NOT 0" into "NOT ans 0".
  if (low == "not") return {};
  return complete_ans_operator(typed);
}

}  // namespace lc

// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 LCOS <lcos@lunduke.com>

#pragma once

#include "options.hpp"
#include "parse.hpp"
#include "value.hpp"

#include <map>
#include <string>
#include <vector>

namespace lc {

// Later faces reuse this environment:
//   graphing binds "x" and samples evaluate_with()
//   RPN pushes Values and calls add_values / mul_values / pow_values
//   a financial face can stay on the same exact Value type
struct Environment {
  std::map<std::string, Value> vars;
  Value ans = Value::rational(0);
  bool has_ans = false;
  // Successful values since the last heading or blank line, excluding totals.
  std::vector<Value> above;
};

struct EvalOutput {
  Value value;
  bool incomplete = false;
  // Programmer mode truncated a non-integer toward zero before masking.
  bool truncated = false;
  bool cancelled = false;
  int error_begin = -1;
  int error_end = -1;
  std::string suggestion;
};

struct WordView {
  bool ok = false;
  std::string error;
  std::string hex;
  std::string dec;
  std::string oct;
  std::string bin;
  std::vector<int> bits;
};

class Engine {
 public:
  ParseOutput parse(const std::string& input, const Options& opt) const;
  EvalOutput eval_tree(const Node* node, Environment& env, const Options& opt) const;
  EvalOutput evaluate(const std::string& input, Environment& env, const Options& opt) const;
  EvalOutput preview(const std::string& input, const Environment& env, const Options& opt) const;
  EvalOutput evaluate_with(const std::string& input, const Environment& env,
                           const std::string& name, const Value& bound,
                           const Options& opt) const;
};

Value add_values(const Value& a, const Value& b, const Options& opt);
Value sub_values(const Value& a, const Value& b, const Options& opt);
Value mul_values(const Value& a, const Value& b, const Options& opt);
Value div_values(const Value& a, const Value& b, const Options& opt);
Value pow_values(const Value& a, const Value& b, const Options& opt);
// Named functions used by the algebraic evaluator and by RPN (sin, ln, fact, …).
Value call_named(const std::string& name, const std::vector<Value>& args, const Options& opt);
Value constant_pi(const Options& opt);
Value constant_e(const Options& opt);

WordView word_view(const Value& value, int bits, bool signed_mode);
std::string format_programmer(const Value& value, int base, int bits, bool signed_mode, bool group);
std::string literal_for_bits(const std::vector<int>& bits_lsb, int base, bool signed_mode);
// Parseable programmer literal for Copy Result: 0x/0o/0b prefixes, decimal otherwise.
std::string programmer_copy_text(const Value& value, int base, int bits, bool signed_mode);

}  // namespace lc

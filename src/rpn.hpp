// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 LCOS <lcos@lunduke.com>

#pragma once

#include "eval.hpp"
#include "value.hpp"

#include <string>
#include <vector>

namespace lc {

enum class StackMode { Classic4 = 0, Unlimited = 1 };
enum class DisplayFormat { Normal = 0, Fix = 1, Sci = 2, Eng = 3 };

struct RpnSnapshot {
  std::vector<Value> stack;
  Value lastx = Value::rational(0);
  bool has_lastx = false;
  bool lift_enabled = true;
  bool entering = false;
  std::string entry;
  bool error = false;
  std::string error_text;
  Value memory = Value::rational(0);
  bool memory_set = false;
  bool used = false;
  int filled = 1;
};

// HP-style RPN machine. Classic mode keeps T/Z/Y/X and replicates T.
// Unlimited mode grows and shrinks a dynamic stack. Math uses the same
// GMP/MPFR Value engine as the algebraic faces.
class RpnEngine {
 public:
  RpnEngine();

  void set_options(const Options& opt);
  void set_stack_mode(StackMode mode);
  void set_format(DisplayFormat format, int places);
  StackMode stack_mode() const { return mode_; }
  DisplayFormat format() const { return format_; }
  int places() const { return places_; }

  void digit(char d);
  void decimal();
  void eex();
  void chs();
  void enter();
  void backspace();
  void clx();
  void drop();
  void clst();
  void swap_xy();
  void roll_down();
  void roll_up();
  void recall_lastx();
  void store();
  void recall();
  void binary(char op);
  void unary(const std::string& name);
  void push_pi();
  void push_e();
  void percent();
  void paste_number(const std::string& text);

  bool undo();
  bool redo();
  bool can_undo() const { return !undo_.empty(); }
  bool can_redo() const { return !redo_.empty(); }

  const Value& x() const;
  const Value& y() const;
  int depth() const;
  bool entering() const { return entering_; }
  bool lift_enabled() const { return lift_; }
  bool has_error() const { return error_; }
  const std::string& error_text() const { return error_text_; }
  bool has_lastx() const { return has_lastx_; }
  bool memory_set() const { return memory_set_; }
  const std::string& entry() const { return entry_; }

  // Four display rows, top to bottom. Classic: T Z Y X. Unlimited: 4 3 2 1.
  std::vector<std::string> display_rows() const;
  std::string format_value(const Value& value) const;
  std::string tape_x() const;

  RpnSnapshot snapshot() const;
  void restore(const RpnSnapshot& snap);

 private:
  void push_undo();
  void clear_error();
  bool finish_entry();
  Value parse_entry() const;
  void apply_parsed_entry();
  void lift_stack();
  void drop_stack();
  void set_x(const Value& v);
  Value get_level(int from_x) const;
  void ensure_classic();
  void begin_entry_if_needed();
  bool in_exponent() const;
  void apply_unary_value(const Value& result, const Value& captured);
  std::string format_plain(const Value& value) const;

  Options opt_;
  StackMode mode_ = StackMode::Classic4;
  DisplayFormat format_ = DisplayFormat::Normal;
  int places_ = 4;
  std::vector<Value> stack_;
  Value lastx_ = Value::rational(0);
  bool has_lastx_ = false;
  bool lift_ = true;
  bool entering_ = false;
  std::string entry_;
  bool error_ = false;
  std::string error_text_;
  Value memory_ = Value::rational(0);
  bool memory_set_ = false;
  bool used_ = false;
  int filled_ = 1;
  std::vector<RpnSnapshot> undo_;
  std::vector<RpnSnapshot> redo_;
};

std::string format_rpn_number(const Value& value, DisplayFormat format, int places, int digits, bool fraction);

}  // namespace lc

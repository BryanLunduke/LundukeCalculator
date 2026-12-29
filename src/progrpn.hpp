// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 LCOS <lcos@lunduke.com>

#pragma once

#include "rpn.hpp"
#include "value.hpp"

#include <cstdint>
#include <string>
#include <vector>

namespace lc {

struct ProgRpnSnapshot {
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
  int bits = 64;
  bool signed_mode = false;
  int base = 10;
};

// HP-16C-style integer RPN machine. Classic mode keeps T/Z/Y/X and
// replicates T. Unlimited mode grows and shrinks a dynamic stack. Every
// stack value is masked to the current word after width, sign, and ops.
class ProgRpnEngine {
 public:
  ProgRpnEngine();

  void set_stack_mode(StackMode mode);
  void set_width(int bits);
  void set_signed(bool on);
  void set_base(int base);
  StackMode stack_mode() const { return mode_; }
  int width() const { return bits_; }
  bool signed_mode() const { return signed_; }
  int base() const { return base_; }

  void digit(char d);
  void enter();
  void backspace();
  void clx();
  void drop();
  void clst();
  void swap_xy();
  void roll_down();
  void roll_up();
  void chs();
  void recall_lastx();
  void store();
  void recall();
  void binary(const std::string& op);
  void unary(const std::string& name);
  void paste_text(const std::string& text);
  void set_x_bits(std::uint64_t pattern);
  void toggle_bit(int bit);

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
  std::uint64_t x_pattern() const;

  std::vector<std::string> display_rows() const;
  std::string format_value(const Value& value) const;
  std::string tape_x() const;
  std::string width_label() const;
  std::string base_label() const;

  ProgRpnSnapshot snapshot() const;
  void restore(const ProgRpnSnapshot& snap);

 private:
  void push_undo();
  void clear_error();
  bool finish_entry();
  bool parse_entry(Value& out) const;
  void apply_parsed_entry();
  void lift_stack();
  void drop_stack();
  void set_x(const Value& v);
  Value get_level(int from_x) const;
  void ensure_classic();
  void begin_entry_if_needed();
  void mask_all();
  Value mask_value(const Value& v) const;
  Value word_from_pattern(const mpz_class& pattern) const;
  mpz_class pattern_of(const Value& v) const;
  bool digit_value(char d, int& out) const;
  bool entry_fits(const std::string& text) const;
  bool shift_count(const Value& v, mpz_class& count) const;

  StackMode mode_ = StackMode::Classic4;
  int bits_ = 64;
  bool signed_ = false;
  int base_ = 10;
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
  std::vector<ProgRpnSnapshot> undo_;
  std::vector<ProgRpnSnapshot> redo_;
};

}  // namespace lc

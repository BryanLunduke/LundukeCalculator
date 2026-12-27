// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 LCOS <lcos@lunduke.com>

#pragma once

#include "eval.hpp"

#include <string>
#include <vector>

namespace lc {

enum class LineKind { Expr, Heading, Comment, Blank, Rpn };

struct TapeLine {
  std::string input;
  // Base this line was entered in. A later change of the programmer base or
  // word size does not re-parse it. Word width and signedness are stored with
  // the line so a later BYTE/QWORD switch cannot rewrite an earlier result.
  int input_base = 10;
  bool programmer = false;
  int word_bits = 64;
  bool word_signed = false;
  Value result;
  std::string error;
  int error_begin = -1;
  int error_end = -1;
  std::string suggestion;
  LineKind kind = LineKind::Expr;
  std::string defined;
  std::vector<std::string> refs;
  bool uses_ans = false;
  bool uses_section = false;
  bool in_cycle = false;
  bool analyzed = false;
  // Logged by RPN mode. Recalculate leaves the stored result alone.
  bool rpn = false;
};

// Undo/Redo snapshot. Keeps Programmer and RPN metadata so a restore does
// not re-parse those lines as plain algebraic expressions.
struct TapeMemento {
  std::vector<TapeLine> lines;
};

class Tape {
 public:
  std::vector<TapeLine> lines;
  Environment env;
  // Lines actually evaluated by the most recent recalculate call.
  int last_eval_count = 0;

  void clear();
  void add_line(const std::string& input);
  void add_rpn_line(const std::string& input, const Value& result, const std::string& error = "");
  void set_line(int index, const std::string& input);
  void remove_line(int index);
  void recalculate(const Engine& engine, const Options& opt);
  // Re-evaluates index and every line that depends on it.
  void recalculate_from(const Engine& engine, const Options& opt, int index);
  Environment environment_before(int index) const;

  std::string serialize() const;
  void deserialize(const std::string& text);
  TapeMemento capture_memento() const;
  void restore_memento(const TapeMemento& memento);

 private:
  void analyze_line(int index, const Options& opt);
  void rebuild_graph();
  void eval_dirty(const Engine& engine, const Options& opt, const std::vector<char>& dirty);

  std::vector<std::vector<int>> deps_;
  std::vector<std::vector<int>> cycle_deps_;
  std::vector<std::vector<int>> rev_;
};

bool magic_tape_line(const std::string& trimmed);

}  // namespace lc

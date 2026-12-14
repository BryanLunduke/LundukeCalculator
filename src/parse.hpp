// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 LCOS <lcos@lunduke.com>

#pragma once

#include "value.hpp"

#include <memory>
#include <string>
#include <vector>

namespace lc {

struct UNode {
  enum class Type { Atom, Mul, Div } type = Type::Atom;
  std::string name;
  std::string symbol;
  int exp = 1;
  int begin = 0;
  int end = 0;
  std::vector<UNode> kids;
};

struct Node {
  enum class Kind {
    Number, Ident, Unary, Binary, Call, Convert, Assign, Date, Unit,
    Phrase, Aggregate, Density
  } kind = Kind::Number;
  std::string text;
  mpq_class number;
  int month = 0;
  int day = 0;
  int year = 0;
  bool today = false;
  bool tomorrow = false;
  bool yesterday = false;
  bool implicit = false;
  UNode unit;
  std::vector<std::unique_ptr<Node>> kids;
  int begin = 0;
  int end = 0;
};

struct ParseOutput {
  std::unique_ptr<Node> root;
  std::string error;
  bool incomplete = false;
  int error_begin = -1;
  int error_end = -1;
  bool ok() const { return static_cast<bool>(root); }
};

struct NumSpan {
  int begin = 0;
  int end = 0;
};

// input_base 10 is decimal. 2, 8, and 16 read unprefixed integers in that base.
// phrases is false while a natural phrase parses its own pieces, so a piece
// is not matched as another phrase.
ParseOutput parse_expression(const std::string& input, int input_base = 10, bool phrases = true);
std::vector<NumSpan> number_spans(const std::string& input);
std::string nudge_literal(const std::string& literal, int steps);
std::string nudge_span(const std::string& line, NumSpan span, int steps);
// Rewrites bare hex words (FF, DEADBEEF) to 0x form so a tape line stays
// valid after leaving programmer mode. Assignment targets are left alone.
std::string canonicalize_bare_hex(const std::string& input);
// Rewrite unprefixed programmer literals to 0x/0o/0b so a saved line keeps
// its value after leaving that base. Base 10 keeps the bare-hex rewrite.
std::string canonicalize_input(const std::string& input, int base);

}  // namespace lc

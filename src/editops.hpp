// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 LCOS <lcos@lunduke.com>

#pragma once

#include <string>

namespace lc {

// True when x² / 1/x must wrap the current entry, including a leading unary minus.
bool power_needs_wrap(const std::string& text);

// True when the entry is empty, a lone sign, or ends with an unfinished operator.
bool incomplete_operand(const std::string& text);

// Canonical operator text for continuing from ans. Word operators keep a trailing space.
std::string continue_operator_text(const std::string& text);

// True while typed text could still become a post-equals operator, including HEX "A".
bool ans_operator_prefix(const std::string& typed);

// If typed text is a complete post-equals operator, return the ans continuation.
std::string complete_ans_operator(const std::string& typed);

// Keyboard continuation after equals. Prefix NOT is left alone so "NOT 0"
// stays a new expression; the NOT keypad button still uses complete_ans_operator.
std::string complete_typed_ans_operator(const std::string& typed);

}  // namespace lc

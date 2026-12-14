// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 LCOS <lcos@lunduke.com>

#pragma once

#include "eval.hpp"

#include <string>

namespace lc {

// Closest unit, function, constant, ingredient, or tape name within a small
// edit distance. Empty when nothing is close enough to offer.
std::string suggest_token(const std::string& token, const Environment& env);

// Fills suggestion from an "Unknown name/unit/function '...'" message.
void decorate_error(EvalOutput& out, const Environment& env);

}  // namespace lc

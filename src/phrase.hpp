// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 LCOS <lcos@lunduke.com>

#pragma once

#include <string>
#include <vector>

namespace lc {

// A natural-language line such as "20% off 80". Offsets are into `body`,
// which is the expression with a trailing // comment already removed.
struct PhraseMatch {
  bool ok = false;
  std::string kind;
  std::vector<std::string> parts;
  std::vector<int> begins;
};

PhraseMatch match_phrase(const std::string& body);

}  // namespace lc

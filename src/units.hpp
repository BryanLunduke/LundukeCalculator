// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 LCOS <lcos@lunduke.com>

#pragma once

#include "value.hpp"

#include <string>

namespace lc {

struct UnitInfo {
  std::string symbol;
  Dimensions dim;
  mpq_class factor;
  mpq_class offset;
  bool temperature = false;
  bool ambiguous_meter = false;
  bool customary = false;
  bool found = false;
  // 0 none, 1 calendar year, 2 calendar month. Years also keep a
  // seconds factor so "1 yr in d" still works.
  int calendar = 0;
};

const UnitInfo* lookup_unit(const std::string& name);
bool known_unit(const std::string& name);
std::string dimension_name(const Dimensions& dim, bool affine, bool delta);

}  // namespace lc

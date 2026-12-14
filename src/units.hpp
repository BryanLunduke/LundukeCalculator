// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 LCOS <lcos@lunduke.com>

#pragma once

#include "value.hpp"

#include <string>
#include <vector>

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
  // Fuel consumption written as volume per distance (L/100km). The stored
  // dimension is still distance per volume; the display number is the reciprocal.
  bool inverse = false;
  // 0 absolute, 1 pixel (inch/dpi), 2 em (em_pixels pixels).
  int scale = 0;
  // 0 none, 1 calendar year, 2 calendar month. Years also keep a
  // seconds factor so "1 yr in d" still works.
  int calendar = 0;
};

const UnitInfo* lookup_unit(const std::string& name);
bool known_unit(const std::string& name);
std::vector<std::string> all_unit_names();
std::string dimension_name(const Dimensions& dim, bool affine, bool delta);

// Cooking densities: grams of the ingredient in one US cup.
bool known_ingredient(const std::string& name);
std::string canonical_ingredient(const std::string& name);
mpq_class grams_per_us_cup(const std::string& name);
std::vector<std::string> all_ingredient_names();

}  // namespace lc

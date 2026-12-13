// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 LCOS <lcos@lunduke.com>

#pragma once

namespace lc {

// Tape print/PDF pagination. Coordinates are in PDF points.
struct PagePlan {
  int lines_per_page = 1;
  int pages = 1;
  double top = 52;
  double bottom = 40;
  double row = 32;
};

inline PagePlan plan_pages(int line_count, double page_height) {
  PagePlan plan;
  const double usable = page_height - plan.top - plan.bottom;
  int per = static_cast<int>(usable / plan.row);
  if (per < 1) per = 1;
  plan.lines_per_page = per;
  if (line_count <= 0) {
    plan.pages = 1;
  } else {
    plan.pages = (line_count + per - 1) / per;
  }
  return plan;
}

// True when line `index_on_page` (0-based within the page) ends above the margin.
inline bool line_fits(const PagePlan& plan, int index_on_page, double page_height) {
  if (index_on_page < 0 || index_on_page >= plan.lines_per_page) return false;
  const double y_end = plan.top + static_cast<double>(index_on_page + 1) * plan.row;
  return y_end <= page_height - plan.bottom + 0.01;
}

}  // namespace lc

// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 LCOS <lcos@lunduke.com>

#include "facepanel.hpp"

#include "theme.hpp"

#include <algorithm>

namespace lc {

FacePanel::FacePanel() : Gtk::Box(Gtk::ORIENTATION_VERTICAL) {
  set_app_paintable(true);
  get_style_context()->add_class("face-panel");
  restyle();
}

void FacePanel::restyle() {
  auto ctx = get_style_context();
  ctx->remove_class("theme-classic");
  ctx->remove_class("theme-braun");
  ctx->remove_class("theme-amber");
  if (current_theme() == ChassisTheme::Braun) ctx->add_class("theme-braun");
  else if (current_theme() == ChassisTheme::Amber) ctx->add_class("theme-amber");
  else ctx->add_class("theme-classic");
  queue_draw();
}

bool FacePanel::on_draw(const Cairo::RefPtr<Cairo::Context>& cr) {
  const int w = std::max(1, get_allocated_width());
  const int h = std::max(1, get_allocated_height());
  paint_chassis(cr, w, h);
  return Gtk::Box::on_draw(cr);
}

}  // namespace lc

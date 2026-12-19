// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 LCOS <lcos@lunduke.com>

#pragma once

#include <gtkmm/box.h>

namespace lc {

// Matte hardware chassis behind the LCD and keys.
class FacePanel : public Gtk::Box {
 public:
  FacePanel();
  void restyle();

 protected:
  bool on_draw(const Cairo::RefPtr<Cairo::Context>& cr) override;
};

}  // namespace lc

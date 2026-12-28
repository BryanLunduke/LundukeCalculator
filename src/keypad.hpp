// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 LCOS <lcos@lunduke.com>

#pragma once

#include <gtkmm/button.h>
#include <gtkmm/grid.h>

#include <sigc++/connection.h>

#include <map>
#include <string>
#include <vector>

namespace lc {

class Keypad : public Gtk::Grid {
 public:
  enum class Face { Basic, Scientific, Programmer, Rpn, ProgrammerRpn };

  explicit Keypad(Face face);
  ~Keypad() override;
  void flash_key(guint keyval);
  void set_input_base(int base);
  void restyle();

  sigc::signal<void, Glib::ustring> signal_insert;
  sigc::signal<void, Glib::ustring> signal_action;

 private:
  void arm_flash(Gtk::Button* button);

  Face face_;
  std::map<guint, Gtk::Button*> keys_;
  std::vector<Gtk::Button*> digit_keys_;
  std::vector<sigc::connection> flash_conns_;
};

}  // namespace lc

// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 LCOS <lcos@lunduke.com>

#pragma once

#include "value.hpp"

#include <gtkmm/box.h>
#include <gtkmm/checkbutton.h>
#include <gtkmm/entry.h>
#include <gtkmm/label.h>
#include <gtkmm/notebook.h>
#include <gtkmm/radiobutton.h>

#include <string>

namespace lc {

// Programmer pages besides the classic word view: IEEE-754, ASCII, bitfields.
// The word page is filled by the window so the existing bit grid stays put.
class SideTools : public Gtk::Notebook {
 public:
  SideTools();
  Gtk::Box& word_page() { return word_box_; }
  void show_value(const Value& value, int bits, bool signed_mode);
  void select_page(const std::string& name);

  sigc::signal<void, Glib::ustring> signal_insert;
  sigc::signal<void, std::string> signal_literal;

 private:
  void build_float();
  void build_ascii();
  void build_fields();
  void push_literal(std::uint64_t bits, int width);
  void refresh_fields();

  bool updating_ = false;
  int width_ = 64;
  mpz_class word_;
  Gtk::Box word_box_{Gtk::ORIENTATION_VERTICAL, 2};
  Gtk::Box float_box_{Gtk::ORIENTATION_VERTICAL, 2};
  Gtk::Box ascii_box_{Gtk::ORIENTATION_VERTICAL, 2};
  Gtk::Box field_box_{Gtk::ORIENTATION_VERTICAL, 2};
  Gtk::RadioButton f32_{"float32"};
  Gtk::RadioButton f64_{"float64"};
  Gtk::CheckButton sign_{"Sign"};
  Gtk::Entry exponent_;
  Gtk::Entry mantissa_;
  Gtk::Label exact_;
  Gtk::Label kind_;
  Gtk::Entry code_;
  Gtk::Label code_info_;
  Gtk::Entry field_add_;
  Gtk::Box field_rows_{Gtk::ORIENTATION_VERTICAL, 1};
  struct Field {
    std::string name;
    int lo = 0;
    int hi = 0;
    Gtk::Entry* entry = nullptr;
  };
  std::vector<Field> fields_;
};

}  // namespace lc

// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 LCOS <lcos@lunduke.com>

#pragma once

#include "value.hpp"

#include <gtkmm/box.h>
#include <gtkmm/checkbutton.h>
#include <gtkmm/drawingarea.h>
#include <gtkmm/entry.h>
#include <gtkmm/label.h>
#include <gtkmm/liststore.h>
#include <gtkmm/radiobutton.h>
#include <gtkmm/scrolledwindow.h>
#include <gtkmm/treeview.h>
#include <gtkmm/window.h>

#include <string>
#include <vector>

namespace lc {

// Theme-colored sign | exponent | mantissa strip.
class BitStrip : public Gtk::DrawingArea {
 public:
  BitStrip();
  void set_fields(int sign, int exp_bits, int mant_bits);

 protected:
  bool on_draw(const Cairo::RefPtr<Cairo::Context>& cr) override;

 private:
  int sign_ = 0;
  int exp_bits_ = 8;
  int mant_bits_ = 23;
};

// IEEE-754 inspector. Non-modal; the calculator keeps running underneath.
class FloatWindow : public Gtk::Window {
 public:
  explicit FloatWindow(Gtk::Window& parent);
  void show_value(const Value& value, int bits, bool signed_mode);
  void set_float64(bool on);

  sigc::signal<void, std::string> signal_literal;

 private:
  void apply();
  bool on_delete_event(GdkEventAny* event) override;

  void refresh_fields();

  bool updating_ = false;
  bool have_shown_ = false;
  Value shown_;
  Gtk::RadioButton f32_{"float32"};
  Gtk::RadioButton f64_{"float64"};
  Gtk::Label value_;
  Gtk::Label kind_;
  Gtk::CheckButton sign_;
  Gtk::Entry exponent_;
  Gtk::Entry unbiased_;
  Gtk::Entry mantissa_;
  Gtk::Label exact_;
  Gtk::ScrolledWindow exact_scroll_;
  BitStrip strip_;
};

class AsciiWindow : public Gtk::Window {
 public:
  explicit AsciiWindow(Gtk::Window& parent);
  void show_value(const Value& value, int bits, bool signed_mode);
  Glib::ustring code_text() const { return code_.get_text(); }
  Glib::ustring info_text() const { return code_info_.get_text(); }

  sigc::signal<void, Glib::ustring> signal_insert;

 private:
  bool on_delete_event(GdkEventAny* event) override;
  void lookup();

  Gtk::Entry code_;
  Gtk::Label code_info_;
};

class FieldWindow : public Gtk::Window {
 public:
  explicit FieldWindow(Gtk::Window& parent);
  void show_value(const Value& value, int bits, bool signed_mode);
  int row_count() const;
  bool field_at(int index, std::string& name, int& lo, int& hi) const;
  bool try_add_field(const std::string& name, int lo, int hi);
  bool rows_fit() const;
  Glib::ustring hint_text() const { return hint_.get_text(); }
  bool value_text(int index, std::string& value) const;

  sigc::signal<void, std::string> signal_literal;

 private:
  class Columns : public Gtk::TreeModel::ColumnRecord {
   public:
    Columns() {
      add(name);
      add(bits);
      add(value);
      add(lo);
      add(hi);
    }
    Gtk::TreeModelColumn<Glib::ustring> name;
    Gtk::TreeModelColumn<Glib::ustring> bits;
    Gtk::TreeModelColumn<Glib::ustring> value;
    Gtk::TreeModelColumn<int> lo;
    Gtk::TreeModelColumn<int> hi;
  };

  bool on_delete_event(GdkEventAny* event) override;
  bool add_field(const std::string& name, int lo, int hi);
  void refresh();
  void push();
  void fit_to_rows();
  bool is_default_byte(const std::string& name, int lo, int hi, int width) const;
  void rebuild_defaults(int width);

  bool updating_ = false;
  bool signed_mode_ = false;
  int width_ = 0;
  mpz_class word_;
  Columns columns_;
  Glib::RefPtr<Gtk::ListStore> store_;
  Gtk::TreeView view_;
  Gtk::ScrolledWindow* scroll_ = nullptr;
  Gtk::Entry add_;
  Gtk::Label hint_;
};

}  // namespace lc

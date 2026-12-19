// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 LCOS <lcos@lunduke.com>

#pragma once

#include "eval.hpp"

#include <gtkmm/box.h>
#include <gtkmm/button.h>
#include <gtkmm/eventbox.h>
#include <gtkmm/frame.h>
#include <gtkmm/grid.h>
#include <gtkmm/label.h>
#include <gtkmm/radiobutton.h>
#include <gtkmm/togglebutton.h>

#include <vector>

namespace lc {

// The programmer calculator body: base readout, word size, and the bit grid.
// The keypad stays outside so this box can shrink when the bits are hidden.
class ProgFace : public Gtk::Box {
 public:
  ProgFace();

  void set_base(int base);
  void set_width(int bits);
  void set_signed(bool on);
  void set_show_bits(bool on);
  void press_show_bits();
  void show_word(const WordView& view);
  Gtk::Frame& bit_frame() { return bit_frame_; }
  bool show_bits() const { return show_bits_.get_active(); }
  int base() const;

  sigc::signal<void, int> signal_base;
  sigc::signal<void, int> signal_width;
  sigc::signal<void, bool> signal_signed;
  sigc::signal<void, bool> signal_show_bits;
  sigc::signal<void, int> signal_toggle_bit;

 private:
  void build_bases();
  void build_width();
  void build_bits();
  void relayout_bits();
  void mark_selected();
  void choose_base(int base);

  bool updating_ = false;
  int width_ = 64;

  Gtk::Frame base_frame_;
  Gtk::Grid base_grid_;
  Gtk::RadioButton base_hex_;
  Gtk::RadioButton base_dec_;
  Gtk::RadioButton base_oct_;
  Gtk::RadioButton base_bin_;
  Gtk::Label hex_value_;
  Gtk::Label dec_value_;
  Gtk::Label oct_value_;
  Gtk::Label bin_hi_;
  Gtk::Label bin_lo_;
  Gtk::Label bin_hi_idx_;
  Gtk::Label bin_lo_idx_;
  Gtk::EventBox hex_hit_;
  Gtk::EventBox dec_hit_;
  Gtk::EventBox oct_hit_;
  Gtk::EventBox bin_hit_;

  Gtk::Box width_row_{Gtk::ORIENTATION_HORIZONTAL, 6};
  Gtk::RadioButton width8_{"BYTE"};
  Gtk::RadioButton width16_{"WORD"};
  Gtk::RadioButton width32_{"DWORD"};
  Gtk::RadioButton width64_{"QWORD"};
  Gtk::ToggleButton signed_{"Signed"};
  Gtk::ToggleButton show_bits_{"Show bits"};

  Gtk::Frame bit_frame_;
  Gtk::Grid bit_grid_;
  std::vector<Gtk::ToggleButton*> bit_btns_;
  std::vector<Gtk::Label*> bit_heads_;
  std::vector<Gtk::Label*> bit_rows_;
};

}  // namespace lc

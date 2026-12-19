// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 LCOS <lcos@lunduke.com>

#include "progface.hpp"

#include "value.hpp"

#include <algorithm>

#include <gtkmm/eventbox.h>

namespace lc {

namespace {

std::string group_every(const std::string& text, int n) {
  if (n < 1 || text.empty()) return text;
  std::string out;
  const int len = static_cast<int>(text.size());
  for (int i = 0; i < len; ++i) {
    if (i > 0 && (len - i) % n == 0) out.push_back(' ');
    out.push_back(text[static_cast<std::size_t>(i)]);
  }
  return out;
}

std::string digits_only(const std::string& text) {
  std::string out;
  for (char c : text) {
    if (c != ' ') out.push_back(c);
  }
  return out;
}

// Nibbles separated by a space, with a wider gap between bytes.
std::string group_bin_line(const std::string& bits) {
  std::string out;
  for (std::size_t i = 0; i < bits.size(); ++i) {
    if (i > 0 && i % 8 == 0) out += "  ";
    else if (i > 0 && i % 4 == 0) out.push_back(' ');
    out.push_back(bits[i]);
  }
  return out;
}

void style_value(Gtk::Label& label) {
  label.set_xalign(0);
  label.set_selectable(true);
  label.set_line_wrap(false);
  label.set_ellipsize(Pango::ELLIPSIZE_NONE);
  label.set_hexpand(true);
  label.get_style_context()->add_class("mono");
}

void style_name(Gtk::Label& label) {
  label.set_xalign(1);
  label.get_style_context()->add_class("base-name");
  label.set_margin_start(4);
  label.set_margin_end(8);
}

}  // namespace

ProgFace::ProgFace() : Gtk::Box(Gtk::ORIENTATION_VERTICAL, 2) {
  set_margin_start(6);
  set_margin_end(6);
  set_margin_top(2);
  build_bases();
  build_width();
  build_bits();
  pack_start(base_frame_, Gtk::PACK_SHRINK);
  pack_start(width_row_, Gtk::PACK_SHRINK);
  bit_frame_.set_hexpand(true);
  bit_frame_.set_margin_top(2);
  pack_start(bit_frame_, Gtk::PACK_SHRINK);
  set_show_bits(false);
}

void ProgFace::build_bases() {
  base_dec_.join_group(base_hex_);
  base_oct_.join_group(base_hex_);
  base_bin_.join_group(base_hex_);
  base_hex_.set_tooltip_text("Hexadecimal input (F5)");
  base_dec_.set_tooltip_text("Decimal input (F6)");
  base_oct_.set_tooltip_text("Octal input (F7)");
  base_bin_.set_tooltip_text("Binary input (F8)");

  auto name = [](const char* text) {
    auto* label = Gtk::manage(new Gtk::Label(text));
    style_name(*label);
    return label;
  };
  style_value(hex_value_);
  style_value(dec_value_);
  style_value(oct_value_);
  style_value(bin_hi_);
  style_value(bin_lo_);
  bin_hi_idx_.set_xalign(1);
  bin_lo_idx_.set_xalign(1);
  bin_hi_idx_.get_style_context()->add_class("mono");
  bin_lo_idx_.get_style_context()->add_class("mono");
  bin_hi_idx_.set_margin_end(6);
  bin_lo_idx_.set_margin_end(6);

  auto hit = [this](Gtk::EventBox& box, Gtk::RadioButton& radio) {
    box.set_visible_window(true);
    box.add_events(Gdk::BUTTON_PRESS_MASK);
    box.signal_button_press_event().connect([&radio](GdkEventButton*) {
      radio.set_active(true);
      return false;
    });
  };
  hit(hex_hit_, base_hex_);
  hit(dec_hit_, base_dec_);
  hit(oct_hit_, base_oct_);
  hit(bin_hit_, base_bin_);

  auto row = [](Gtk::EventBox& hit, Gtk::RadioButton& radio, Gtk::Label* title, Gtk::Widget& value) {
    auto* box = Gtk::manage(new Gtk::Box(Gtk::ORIENTATION_HORIZONTAL, 4));
    box->pack_start(radio, Gtk::PACK_SHRINK);
    box->pack_start(*title, Gtk::PACK_SHRINK);
    box->pack_start(value, Gtk::PACK_EXPAND_WIDGET);
    hit.add(*box);
    return &hit;
  };

  base_grid_.set_row_spacing(0);
  base_grid_.set_column_spacing(0);
  base_grid_.set_margin_start(2);
  base_grid_.set_margin_end(4);
  base_grid_.set_margin_top(1);
  base_grid_.set_margin_bottom(1);
  base_grid_.attach(*row(hex_hit_, base_hex_, name("HEX"), hex_value_), 0, 0, 1, 1);
  base_grid_.attach(*row(dec_hit_, base_dec_, name("DEC"), dec_value_), 0, 1, 1, 1);
  base_grid_.attach(*row(oct_hit_, base_oct_, name("OCT"), oct_value_), 0, 2, 1, 1);

  auto* bin_box = Gtk::manage(new Gtk::Box(Gtk::ORIENTATION_HORIZONTAL, 4));
  auto* bin_lines = Gtk::manage(new Gtk::Grid());
  bin_lines->set_column_spacing(4);
  bin_lines->set_hexpand(true);
  bin_lines->attach(bin_hi_idx_, 0, 0, 1, 1);
  bin_lines->attach(bin_hi_, 1, 0, 1, 1);
  bin_lines->attach(bin_lo_idx_, 0, 1, 1, 1);
  bin_lines->attach(bin_lo_, 1, 1, 1, 1);
  bin_box->pack_start(base_bin_, Gtk::PACK_SHRINK);
  bin_box->pack_start(*name("BIN"), Gtk::PACK_SHRINK);
  bin_box->pack_start(*bin_lines, Gtk::PACK_EXPAND_WIDGET);
  bin_hit_.add(*bin_box);
  base_grid_.attach(bin_hit_, 0, 3, 1, 1);

  base_frame_.set_shadow_type(Gtk::SHADOW_IN);
  base_frame_.add(base_grid_);

  auto on = [this] {
    if (updating_) return;
    choose_base(base());
  };
  base_hex_.signal_toggled().connect(on);
  base_dec_.signal_toggled().connect(on);
  base_oct_.signal_toggled().connect(on);
  base_bin_.signal_toggled().connect(on);
  base_dec_.set_active(true);
  mark_selected();
}

void ProgFace::build_width() {
  width16_.join_group(width8_);
  width32_.join_group(width8_);
  width64_.join_group(width8_);
  for (Gtk::RadioButton* button : {&width8_, &width16_, &width32_, &width64_}) {
    button->set_mode(false);
    button->get_style_context()->add_class("word-size");
  }
  signed_.get_style_context()->add_class("word-size");
  show_bits_.get_style_context()->add_class("word-size");
  auto* linked = Gtk::manage(new Gtk::Box(Gtk::ORIENTATION_HORIZONTAL, 0));
  linked->get_style_context()->add_class("linked");
  linked->pack_start(width8_, Gtk::PACK_SHRINK);
  linked->pack_start(width16_, Gtk::PACK_SHRINK);
  linked->pack_start(width32_, Gtk::PACK_SHRINK);
  linked->pack_start(width64_, Gtk::PACK_SHRINK);
  width8_.set_tooltip_text("8-bit byte (F9)");
  width16_.set_tooltip_text("16-bit word (F10)");
  width32_.set_tooltip_text("32-bit dword (F11)");
  width64_.set_tooltip_text("64-bit qword (F12)");
  width64_.set_active(true);
  signed_.set_tooltip_text("Interpret the word as a signed integer");
  show_bits_.set_tooltip_text("Show or hide the bit grid");

  width_row_.pack_start(*linked, Gtk::PACK_SHRINK);
  width_row_.pack_start(signed_, Gtk::PACK_SHRINK);
  width_row_.pack_end(show_bits_, Gtk::PACK_SHRINK);

  auto on_width = [this] {
    if (updating_) return;
    int bits = 64;
    if (width8_.get_active()) bits = 8;
    else if (width16_.get_active()) bits = 16;
    else if (width32_.get_active()) bits = 32;
    width_ = bits;
    relayout_bits();
    signal_width.emit(bits);
  };
  width8_.signal_toggled().connect(on_width);
  width16_.signal_toggled().connect(on_width);
  width32_.signal_toggled().connect(on_width);
  width64_.signal_toggled().connect(on_width);
  signed_.signal_toggled().connect([this] {
    if (updating_) return;
    signal_signed.emit(signed_.get_active());
  });
  show_bits_.signal_toggled().connect([this] {
    if (updating_) return;
    const bool on = show_bits_.get_active();
    // set_visible alone leaves the grid children hidden. Use the same
    // show_all / hide path as set_show_bits so the bits appear immediately.
    bit_frame_.set_no_show_all(!on);
    if (on) {
      bit_frame_.show_all();
      relayout_bits();
    } else {
      bit_frame_.hide();
    }
    signal_show_bits.emit(on);
  });
}

void ProgFace::build_bits() {
  bit_grid_.set_column_spacing(1);
  bit_grid_.set_row_spacing(0);
  bit_grid_.set_margin_start(2);
  bit_grid_.set_margin_end(2);
  bit_grid_.set_margin_top(1);
  bit_grid_.set_margin_bottom(1);
  bit_grid_.set_hexpand(true);
  bit_grid_.set_halign(Gtk::ALIGN_FILL);
  for (int i = 0; i < 16; ++i) {
    auto* head = Gtk::manage(new Gtk::Label(""));
    head->set_xalign(0.5);
    head->get_style_context()->add_class("bit-index");
    bit_heads_.push_back(head);
  }
  for (int i = 0; i < 4; ++i) {
    auto* row = Gtk::manage(new Gtk::Label(""));
    row->set_xalign(1);
    row->set_width_chars(2);
    row->get_style_context()->add_class("bit-index");
    bit_rows_.push_back(row);
  }
  for (int i = 0; i < 64; ++i) {
    auto* button = Gtk::manage(new Gtk::ToggleButton("0"));
    button->get_style_context()->add_class("bitcell");
    button->set_hexpand(true);
    button->set_halign(Gtk::ALIGN_FILL);
    button->set_vexpand(false);
    button->set_size_request(16, 18);
    button->set_can_focus(false);
    const int bit = i;
    button->signal_toggled().connect([this, bit] {
      if (updating_) return;
      signal_toggle_bit.emit(bit);
    });
    bit_btns_.push_back(button);
  }
  bit_frame_.set_shadow_type(Gtk::SHADOW_IN);
  bit_frame_.add(bit_grid_);
  relayout_bits();
}

void ProgFace::relayout_bits() {
  for (Gtk::Widget* child : bit_grid_.get_children()) bit_grid_.remove(*child);
  const int cols = width_ <= 16 ? width_ : 16;
  const int rows = std::max(1, width_ / std::max(1, cols));
  const int nibbles = std::max(1, cols / 4);
  // Column 0 is the row label (63 / 47 / 31 / 15). Each later nibble is a
  // narrow index of that nibble's own high bit, then four equal cells.
  auto button_col = [](int nibble) { return 1 + nibble * 5; };
  int head_i = 0;
  for (int r = 0; r < rows && r < 4; ++r) {
    const int msb = width_ - 1 - r * cols;
    Gtk::Label* row_label = bit_rows_[static_cast<std::size_t>(r)];
    row_label->set_text(std::to_string(msb));
    row_label->set_width_chars(2);
    row_label->show();
    bit_grid_.attach(*row_label, 0, r, 1, 1);
    for (int n = 1; n < nibbles; ++n) {
      Gtk::Label* head = bit_heads_[static_cast<std::size_t>(head_i++)];
      head->set_text(std::to_string(msb - n * 4));
      head->set_xalign(1);
      head->set_width_chars(2);
      head->set_margin_start(6);
      head->set_hexpand(false);
      head->show();
      bit_grid_.attach(*head, button_col(n) - 1, r, 1, 1);
    }
  }
  for (int bit = 0; bit < 64; ++bit) {
    Gtk::ToggleButton* button = bit_btns_[static_cast<std::size_t>(bit)];
    if (bit >= width_) {
      button->hide();
      continue;
    }
    const int from_msb = width_ - 1 - bit;
    const int col = from_msb % cols;
    const int row = from_msb / cols;
    const int nibble = col / 4;
    const int within = col % 4;
    button->set_tooltip_text("Bit " + std::to_string(bit));
    button->show();
    bit_grid_.attach(*button, button_col(nibble) + within, row, 1, 1);
  }
  if (show_bits_.get_active()) {
    bit_grid_.show_all();
    for (int bit = width_; bit < 64; ++bit) bit_btns_[static_cast<std::size_t>(bit)]->hide();
    for (int r = rows; r < 4; ++r) bit_rows_[static_cast<std::size_t>(r)]->hide();
    for (int h = head_i; h < static_cast<int>(bit_heads_.size()); ++h) bit_heads_[static_cast<std::size_t>(h)]->hide();
  }
}

void ProgFace::mark_selected() {
  auto mark = [](Gtk::EventBox& box, bool on) {
    if (on) box.get_style_context()->add_class("base-selected");
    else box.get_style_context()->remove_class("base-selected");
  };
  mark(hex_hit_, base_hex_.get_active());
  mark(dec_hit_, base_dec_.get_active());
  mark(oct_hit_, base_oct_.get_active());
  mark(bin_hit_, base_bin_.get_active());
}

void ProgFace::choose_base(int base) {
  mark_selected();
  signal_base.emit(base);
}

int ProgFace::base() const {
  if (base_hex_.get_active()) return 16;
  if (base_oct_.get_active()) return 8;
  if (base_bin_.get_active()) return 2;
  return 10;
}

void ProgFace::set_base(int base) {
  updating_ = true;
  if (base == 16) base_hex_.set_active(true);
  else if (base == 8) base_oct_.set_active(true);
  else if (base == 2) base_bin_.set_active(true);
  else base_dec_.set_active(true);
  updating_ = false;
  mark_selected();
}

void ProgFace::set_width(int bits) {
  updating_ = true;
  width_ = bits;
  if (bits == 8) width8_.set_active(true);
  else if (bits == 16) width16_.set_active(true);
  else if (bits == 32) width32_.set_active(true);
  else {
    width_ = 64;
    width64_.set_active(true);
  }
  updating_ = false;
  relayout_bits();
}

void ProgFace::set_signed(bool on) {
  updating_ = true;
  signed_.set_active(on);
  updating_ = false;
}

void ProgFace::press_show_bits() {
  show_bits_.set_active(!show_bits_.get_active());
}

void ProgFace::set_show_bits(bool on) {
  updating_ = true;
  show_bits_.set_active(on);
  updating_ = false;
  bit_frame_.set_no_show_all(!on);
  if (on) bit_frame_.show_all();
  else bit_frame_.hide();
}

void ProgFace::show_word(const WordView& view) {
  const std::string dash = "—";
  if (!view.ok) {
    hex_value_.set_text(view.error.empty() ? dash : view.error);
    dec_value_.set_text(dash);
    oct_value_.set_text(dash);
    bin_hi_.set_text(dash);
    bin_lo_.set_text("");
    bin_hi_idx_.set_text("");
    bin_lo_idx_.set_text("");
    bin_lo_.hide();
    bin_lo_idx_.hide();
    updating_ = true;
    for (Gtk::ToggleButton* button : bit_btns_) {
      button->set_active(false);
      button->set_label("0");
    }
    updating_ = false;
    return;
  }
  hex_value_.set_text(group_every(view.hex, 4));
  dec_value_.set_text(group_digits(view.dec));
  oct_value_.set_text(group_every(view.oct, 3));
  const std::string raw = digits_only(view.bin);
  if (width_ >= 64 && raw.size() >= 64) {
    bin_hi_idx_.set_text("63..32");
    bin_lo_idx_.set_text("31..0");
    bin_hi_.set_text(group_bin_line(raw.substr(0, 32)));
    bin_lo_.set_text(group_bin_line(raw.substr(32, 32)));
    bin_hi_idx_.show();
    bin_lo_idx_.show();
    bin_lo_.show();
  } else {
    bin_hi_idx_.set_text("");
    bin_hi_idx_.hide();
    bin_lo_idx_.hide();
    bin_lo_.hide();
    bin_hi_.set_text(group_bin_line(raw));
  }
  updating_ = true;
  for (int i = 0; i < 64; ++i) {
    const bool on = i < static_cast<int>(view.bits.size()) && view.bits[static_cast<std::size_t>(i)] != 0;
    bit_btns_[static_cast<std::size_t>(i)]->set_active(on);
    bit_btns_[static_cast<std::size_t>(i)]->set_label(on ? "1" : "0");
  }
  updating_ = false;
}

}  // namespace lc

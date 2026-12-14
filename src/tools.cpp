// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 LCOS <lcos@lunduke.com>

#include "tools.hpp"

#include "floatbits.hpp"
#include "text.hpp"

#include <cstdio>

#include <gtkmm/button.h>
#include <gtkmm/checkbutton.h>
#include <gtkmm/entry.h>
#include <gtkmm/grid.h>
#include <gtkmm/label.h>
#include <gtkmm/radiobutton.h>
#include <gtkmm/scrolledwindow.h>

namespace lc {

namespace {

mpz_class low_bits(const Value& value, int width) {
  mpz_class n = 0;
  if (!value.ok() || !value.is_rational() || !value.dimensionless() || value.is_percent || value.is_date) {
    return n;
  }
  if (mpz_cmp_ui(value.q().get_den_mpz_t(), 1) != 0) return n;
  mpz_set(n.get_mpz_t(), value.q().get_num_mpz_t());
  if (n < 0) {
    mpz_class mod;
    mpz_ui_pow_ui(mod.get_mpz_t(), 2, static_cast<unsigned long>(width));
    n += mod;
  }
  mpz_class mask;
  mpz_ui_pow_ui(mask.get_mpz_t(), 2, static_cast<unsigned long>(width));
  mask -= 1;
  n &= mask;
  return n;
}

std::uint64_t low64(const mpz_class& word) {
  if (!mpz_fits_ulong_p(word.get_mpz_t())) {
    mpz_class masked = word;
    mpz_class mask;
    mpz_ui_pow_ui(mask.get_mpz_t(), 2, 64);
    mask -= 1;
    masked &= mask;
    if (!mpz_fits_ulong_p(masked.get_mpz_t())) return 0;
    return mpz_get_ui(masked.get_mpz_t());
  }
  return mpz_get_ui(word.get_mpz_t());
}

}  // namespace

SideTools::SideTools() {
  set_scrollable(true);
  set_show_border(true);
  word_box_.set_margin_start(2);
  word_box_.set_margin_end(2);
  append_page(word_box_, "Word");
  build_float();
  build_ascii();
  build_fields();
  append_page(float_box_, "Float");
  append_page(ascii_box_, "ASCII");
  append_page(field_box_, "Fields");
}

void SideTools::select_page(const std::string& name) {
  if (name == "float") set_current_page(1);
  else if (name == "ascii") set_current_page(2);
  else if (name == "fields" || name == "field") set_current_page(3);
  else set_current_page(0);
}

void SideTools::push_literal(std::uint64_t bits, int width) {
  if (width <= 32) bits &= 0xffffffffULL;
  std::string hex = "0x";
  const int nibbles = width <= 32 ? 8 : 16;
  for (int i = nibbles - 1; i >= 0; --i) {
    const int n = static_cast<int>((bits >> (i * 4)) & 0xF);
    hex.push_back(static_cast<char>(n < 10 ? '0' + n : 'A' + n - 10));
  }
  signal_literal.emit(hex);
}

void SideTools::build_float() {
  f64_.join_group(f32_);
  f32_.set_active(true);
  exact_.set_xalign(0);
  exact_.set_selectable(true);
  exact_.set_ellipsize(Pango::ELLIPSIZE_END);
  exact_.set_max_width_chars(28);
  kind_.set_xalign(0);
  exponent_.set_width_chars(4);
  mantissa_.set_width_chars(8);
  mantissa_.set_hexpand(true);
  auto* row = Gtk::manage(new Gtk::Box(Gtk::ORIENTATION_HORIZONTAL, 6));
  row->pack_start(f32_, Gtk::PACK_SHRINK);
  row->pack_start(f64_, Gtk::PACK_SHRINK);
  row->pack_start(sign_, Gtk::PACK_SHRINK);
  auto* exp_row = Gtk::manage(new Gtk::Box(Gtk::ORIENTATION_HORIZONTAL, 4));
  exp_row->pack_start(*Gtk::manage(new Gtk::Label("Exp")), Gtk::PACK_SHRINK);
  exp_row->pack_start(exponent_, Gtk::PACK_SHRINK);
  exp_row->pack_start(*Gtk::manage(new Gtk::Label("Mant")), Gtk::PACK_SHRINK);
  exp_row->pack_start(mantissa_, Gtk::PACK_EXPAND_WIDGET);
  auto* apply = Gtk::manage(new Gtk::Button("Use these bits"));
  apply->set_halign(Gtk::ALIGN_START);
  apply->signal_clicked().connect([this] {
    if (updating_) return;
    const int width = f64_.get_active() ? 64 : 32;
    const int exp_bits = width == 32 ? 8 : 11;
    const int mant_bits = width == 32 ? 23 : 52;
    std::uint64_t exp = 0;
    std::uint64_t mant = 0;
    try {
      exp = std::stoull(trim_copy(exponent_.get_text()), nullptr, 0);
      mant = std::stoull(trim_copy(mantissa_.get_text().empty() ? "0" : mantissa_.get_text()), nullptr, 0);
    } catch (...) {
      return;
    }
    const std::uint64_t bits = encode_ieee(sign_.get_active() ? 1 : 0, exp & ((1ULL << exp_bits) - 1),
                                          mant & ((mant_bits == 63) ? ~0ULL : ((1ULL << mant_bits) - 1)), width);
    push_literal(bits, width);
  });
  float_box_.pack_start(*row, Gtk::PACK_SHRINK);
  float_box_.pack_start(kind_, Gtk::PACK_SHRINK);
  float_box_.pack_start(exact_, Gtk::PACK_SHRINK);
  float_box_.pack_start(*exp_row, Gtk::PACK_SHRINK);
  float_box_.pack_start(*apply, Gtk::PACK_SHRINK);
  float_box_.set_margin_top(2);
  float_box_.set_margin_bottom(2);
}

void SideTools::build_ascii() {
  code_.set_placeholder_text("65, U+00A3, or 'A'");
  code_info_.set_xalign(0);
  code_info_.set_selectable(true);
  auto* row = Gtk::manage(new Gtk::Box(Gtk::ORIENTATION_HORIZONTAL, 4));
  row->pack_start(code_, Gtk::PACK_EXPAND_WIDGET);
  auto* insert = Gtk::manage(new Gtk::Button("Insert"));
  row->pack_start(*insert, Gtk::PACK_SHRINK);
  auto show = [this] {
    std::uint32_t cp = 0;
    if (!parse_codepoint(code_.get_text(), cp)) {
      code_info_.set_text("Enter a code point");
      return;
    }
    const char* name = ascii_name(cp);
    const std::string utf = utf8_from_codepoint(cp);
    std::string text = "U+" + [&] {
      char buf[16];
      std::snprintf(buf, sizeof(buf), "%04X", cp);
      return std::string(buf);
    }();
    if (name) text += std::string("  ") + name;
    else if (!utf.empty() && cp >= 32) text += "  " + utf;
    code_info_.set_text(text);
  };
  code_.signal_changed().connect(show);
  insert->signal_clicked().connect([this] {
    std::uint32_t cp = 0;
    if (!parse_codepoint(code_.get_text(), cp)) return;
    if (cp >= 32 && cp != 127 && cp <= 0x10FFFF) signal_insert.emit(utf8_from_codepoint(cp));
    else {
      char buf[16];
      std::snprintf(buf, sizeof(buf), "U+%04X", cp);
      signal_insert.emit(buf);
    }
  });
  auto* scroll = Gtk::manage(new Gtk::ScrolledWindow());
  scroll->set_policy(Gtk::POLICY_NEVER, Gtk::POLICY_AUTOMATIC);
  scroll->set_size_request(-1, 88);
  auto* grid = Gtk::manage(new Gtk::Grid());
  grid->set_column_spacing(1);
  grid->set_row_spacing(1);
  for (int cp = 32; cp < 127; ++cp) {
    const int col = (cp - 32) % 16;
    const int row_i = (cp - 32) / 16;
    std::string label(1, static_cast<char>(cp));
    auto* button = Gtk::manage(new Gtk::Button(label));
    button->set_can_focus(false);
    button->get_style_context()->add_class("bit");
    const int point = cp;
    button->signal_clicked().connect([this, point] {
      code_.set_text(std::to_string(point));
      signal_insert.emit(std::string(1, static_cast<char>(point)));
    });
    grid->attach(*button, col, row_i, 1, 1);
  }
  scroll->add(*grid);
  ascii_box_.pack_start(*row, Gtk::PACK_SHRINK);
  ascii_box_.pack_start(code_info_, Gtk::PACK_SHRINK);
  ascii_box_.pack_start(*scroll, Gtk::PACK_SHRINK);
}

void SideTools::refresh_fields() {
  updating_ = true;
  for (Field& field : fields_) {
    if (!field.entry) continue;
    const mpz_class v = extract_field(word_, field.lo, field.hi);
    field.entry->set_text(v.get_str());
  }
  updating_ = false;
}

void SideTools::build_fields() {
  auto add_field = [this](const std::string& name, int lo, int hi) {
    if (hi < lo) return;
    auto* row = Gtk::manage(new Gtk::Box(Gtk::ORIENTATION_HORIZONTAL, 4));
    auto* label = Gtk::manage(new Gtk::Label(name + " " + std::to_string(hi) + ":" + std::to_string(lo)));
    label->set_xalign(0);
    label->set_size_request(110, -1);
    auto* entry = Gtk::manage(new Gtk::Entry());
    entry->set_width_chars(8);
    row->pack_start(*label, Gtk::PACK_SHRINK);
    row->pack_start(*entry, Gtk::PACK_EXPAND_WIDGET);
    field_rows_.pack_start(*row, Gtk::PACK_SHRINK);
    Field field;
    field.name = name;
    field.lo = lo;
    field.hi = hi;
    field.entry = entry;
    const int index = static_cast<int>(fields_.size());
    fields_.push_back(field);
    entry->signal_activate().connect([this, index] {
      if (updating_ || index < 0 || index >= static_cast<int>(fields_.size())) return;
      const Field& f = fields_[static_cast<std::size_t>(index)];
      try {
        mpz_class value(trim_copy(f.entry->get_text()));
        word_ = insert_field(word_, f.lo, f.hi, value, width_);
        signal_literal.emit(word_.get_str());
      } catch (...) {
      }
    });
  };
  for (int byte = 0; byte < 4; ++byte) {
    add_field("byte" + std::to_string(byte), byte * 8, byte * 8 + 7);
  }
  field_add_.set_placeholder_text("name lo:hi");
  auto* add = Gtk::manage(new Gtk::Button("Add field"));
  add->signal_clicked().connect([this, add_field] {
    const std::string text = trim_copy(field_add_.get_text());
    const auto sp = text.find(' ');
    const auto colon = text.find(':');
    if (sp == std::string::npos || colon == std::string::npos || colon < sp) return;
    try {
      const int hi = std::stoi(text.substr(sp + 1, colon - sp - 1));
      const int lo = std::stoi(text.substr(colon + 1));
      add_field(text.substr(0, sp), lo, hi);
      field_add_.set_text("");
      field_rows_.show_all();
      refresh_fields();
    } catch (...) {
    }
  });
  auto* add_row = Gtk::manage(new Gtk::Box(Gtk::ORIENTATION_HORIZONTAL, 4));
  add_row->pack_start(field_add_, Gtk::PACK_EXPAND_WIDGET);
  add_row->pack_start(*add, Gtk::PACK_SHRINK);
  auto* scroll = Gtk::manage(new Gtk::ScrolledWindow());
  scroll->set_policy(Gtk::POLICY_NEVER, Gtk::POLICY_AUTOMATIC);
  scroll->set_size_request(-1, 128);
  scroll->add(field_rows_);
  field_box_.pack_start(*scroll, Gtk::PACK_SHRINK);
  field_box_.pack_start(*add_row, Gtk::PACK_SHRINK);
}

void SideTools::show_value(const Value& value, int bits, bool signed_mode) {
  (void)signed_mode;
  width_ = bits;
  word_ = low_bits(value, bits);
  const int float_width = f64_.get_active() ? 64 : 32;
  const IeeeView view = decode_ieee(low64(word_), float_width);
  updating_ = true;
  sign_.set_active(view.sign != 0);
  exponent_.set_text(std::to_string(view.exponent));
  mantissa_.set_text([&] {
    char buf[32];
    std::snprintf(buf, sizeof(buf), "0x%llX", static_cast<unsigned long long>(view.mantissa));
    return std::string(buf);
  }());
  kind_.set_text(view.kind);
  exact_.set_text(view.exact);
  updating_ = false;
  refresh_fields();
}

}  // namespace lc

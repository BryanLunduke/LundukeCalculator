// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 LCOS <lcos@lunduke.com>

#include "tools.hpp"

#include "floatbits.hpp"
#include "text.hpp"

#include <algorithm>
#include <cstdio>
#include <cstring>

#include <gtkmm/button.h>
#include <gtkmm/cellrenderertext.h>
#include <gtkmm/grid.h>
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
  mpz_class masked = word;
  mpz_class mask;
  mpz_ui_pow_ui(mask.get_mpz_t(), 2, 64);
  mask -= 1;
  masked &= mask;
  std::uint64_t out = 0;
  for (int i = 0; i < 64; ++i) {
    if (mpz_tstbit(masked.get_mpz_t(), i)) out |= (std::uint64_t{1} << i);
  }
  return out;
}

std::string hex_word(std::uint64_t bits, int width) {
  if (width <= 32) bits &= 0xffffffffULL;
  std::string hex = "0x";
  const int nibbles = width <= 32 ? 8 : 16;
  for (int i = nibbles - 1; i >= 0; --i) {
    const int n = static_cast<int>((bits >> (i * 4)) & 0xF);
    hex.push_back(static_cast<char>(n < 10 ? '0' + n : 'A' + n - 10));
  }
  return hex;
}

std::string class_name(const std::string& kind) {
  if (kind == "normal") return "Normal";
  if (kind == "subnormal") return "Subnormal";
  if (kind == "infinite") return "Infinity";
  if (kind == "nan") return "NaN";
  if (kind == "zero") return "Zero";
  if (kind.empty()) return "—";
  return kind;
}

// Everyday normals keep the exact decimal. Subnormals and extreme exponents
// use a short scientific form so the Value row stays one readable line.
std::string compact_value_text(const IeeeView& view, std::uint64_t bits) {
  if (view.exact.empty()) return "—";
  if (view.kind == "zero" || view.kind == "infinite" || view.kind == "nan") return view.exact;
  const long long unbiased = static_cast<long long>(view.exponent) - view.bias;
  const bool extreme = view.kind == "subnormal" || view.exact.size() > 24 || unbiased > 20 || unbiased < -20;
  if (!extreme) return view.exact;
  char buf[64];
  if (view.width == 32) {
    float number = 0;
    const std::uint32_t raw = static_cast<std::uint32_t>(bits);
    std::memcpy(&number, &raw, sizeof(number));
    std::snprintf(buf, sizeof(buf), "%.9g", static_cast<double>(number));
  } else {
    double number = 0;
    std::memcpy(&number, &bits, sizeof(number));
    std::snprintf(buf, sizeof(buf), "%.17g", number);
  }
  return buf;
}

Gdk::RGBA mix_color(const Gdk::RGBA& a, const Gdk::RGBA& b, double t) {
  Gdk::RGBA out;
  out.set_red(a.get_red() * (1.0 - t) + b.get_red() * t);
  out.set_green(a.get_green() * (1.0 - t) + b.get_green() * t);
  out.set_blue(a.get_blue() * (1.0 - t) + b.get_blue() * t);
  out.set_alpha(1);
  return out;
}

void place(Gtk::Window& window, Gtk::Window& parent, int w, int h, int x, int y) {
  window.set_transient_for(parent);
  window.set_modal(false);
  window.set_type_hint(Gdk::WINDOW_TYPE_HINT_DIALOG);
  window.set_default_size(w, h);
  window.set_gravity(Gdk::GRAVITY_NORTH_WEST);
  window.signal_map().connect_notify([&window, x, y] { window.move(x, y); });
}

Gtk::Label* field_label(const char* text) {
  auto* label = Gtk::manage(new Gtk::Label(text));
  label->set_xalign(1);
  label->set_margin_end(8);
  return label;
}

}  // namespace

BitStrip::BitStrip() {
  set_size_request(120, 28);
  set_hexpand(true);
}

void BitStrip::set_fields(int sign, int exp_bits, int mant_bits) {
  sign_ = sign ? 1 : 0;
  exp_bits_ = exp_bits < 1 ? 1 : exp_bits;
  mant_bits_ = mant_bits < 1 ? 1 : mant_bits;
  queue_draw();
}

bool BitStrip::on_draw(const Cairo::RefPtr<Cairo::Context>& cr) {
  const int width = std::max(1, get_allocated_width());
  const int height = std::max(1, get_allocated_height());
  auto ctx = get_style_context();
  Gdk::RGBA fg = ctx->get_color(ctx->get_state());
  Gdk::RGBA bg;
  Gdk::RGBA selected;
  if (!ctx->lookup_color("theme_bg_color", bg)) bg = fg;
  if (!ctx->lookup_color("theme_selected_bg_color", selected)) selected = fg;
  const Gdk::RGBA sign_c = selected;
  const Gdk::RGBA exp_c = mix_color(selected, fg, 0.55);
  const Gdk::RGBA mant_c = mix_color(bg, fg, 0.55);
  const int total = 1 + exp_bits_ + mant_bits_;
  const double sign_w = std::max(22.0, static_cast<double>(width) / static_cast<double>(total));
  const double rest = std::max(1.0, static_cast<double>(width) - sign_w);
  const double unit = rest / static_cast<double>(exp_bits_ + mant_bits_);
  auto paint = [&](double x, double w, const Gdk::RGBA& color, const char* caption) {
    cr->set_source_rgba(color.get_red(), color.get_green(), color.get_blue(), 0.9);
    cr->rectangle(x, 0, std::max(1.0, w), height);
    cr->fill();
    if (w < 18) return;
    auto layout = create_pango_layout(caption);
    layout->set_font_description(Pango::FontDescription("DejaVu Sans 8"));
    int tw = 0;
    int th = 0;
    layout->get_pixel_size(tw, th);
    Gdk::RGBA ink;
    if (!ctx->lookup_color("theme_selected_fg_color", ink)) ink.set_rgba(1, 1, 1, 1);
    cr->set_source_rgba(ink.get_red(), ink.get_green(), ink.get_blue(), 1);
    cr->move_to(x + std::max(2.0, (w - tw) / 2.0), (height - th) / 2.0);
    layout->show_in_cairo_context(cr);
  };
  paint(0, sign_w, sign_c, sign_ ? "S1" : "S0");
  paint(sign_w, unit * exp_bits_, exp_c, "exp");
  paint(sign_w + unit * exp_bits_, unit * mant_bits_, mant_c, "mantissa");
  return true;
}

FloatWindow::FloatWindow(Gtk::Window& parent) {
  set_title("Float Inspector");
  place(*this, parent, 480, 320, 48, 28);
  f64_.join_group(f32_);
  f32_.set_active(true);
  value_.set_xalign(0);
  value_.set_selectable(true);
  value_.set_ellipsize(Pango::ELLIPSIZE_NONE);
  value_.set_max_width_chars(42);
  kind_.set_xalign(0);
  exact_.set_xalign(0);
  exact_.set_yalign(0);
  exact_.set_selectable(true);
  exact_.set_line_wrap(true);
  exact_.set_line_wrap_mode(Pango::WRAP_CHAR);
  exact_.set_max_width_chars(42);
  exact_scroll_.set_policy(Gtk::POLICY_NEVER, Gtk::POLICY_AUTOMATIC);
  exact_scroll_.set_shadow_type(Gtk::SHADOW_IN);
  exact_scroll_.set_min_content_height(80);
  exact_scroll_.set_max_content_height(120);
  exact_scroll_.set_propagate_natural_height(true);
  exact_scroll_.add(exact_);
  exponent_.set_width_chars(8);
  unbiased_.set_width_chars(8);
  mantissa_.set_width_chars(16);
  mantissa_.set_hexpand(true);

  auto* grid = Gtk::manage(new Gtk::Grid());
  grid->set_row_spacing(6);
  grid->set_column_spacing(6);
  grid->set_margin_start(12);
  grid->set_margin_end(12);
  grid->set_margin_top(10);
  grid->set_margin_bottom(10);
  auto* widths = Gtk::manage(new Gtk::Box(Gtk::ORIENTATION_HORIZONTAL, 8));
  widths->pack_start(f32_, Gtk::PACK_SHRINK);
  widths->pack_start(f64_, Gtk::PACK_SHRINK);
  grid->attach(*widths, 0, 0, 2, 1);
  grid->attach(*field_label("Value"), 0, 1, 1, 1);
  grid->attach(value_, 1, 1, 1, 1);
  grid->attach(*field_label("Class"), 0, 2, 1, 1);
  grid->attach(kind_, 1, 2, 1, 1);
  grid->attach(*field_label("Sign"), 0, 3, 1, 1);
  grid->attach(sign_, 1, 3, 1, 1);
  grid->attach(*field_label("Exponent, biased"), 0, 4, 1, 1);
  grid->attach(exponent_, 1, 4, 1, 1);
  grid->attach(*field_label("Exponent, unbiased"), 0, 5, 1, 1);
  grid->attach(unbiased_, 1, 5, 1, 1);
  grid->attach(*field_label("Mantissa"), 0, 6, 1, 1);
  grid->attach(mantissa_, 1, 6, 1, 1);
  grid->attach(*field_label("Exact decimal"), 0, 7, 1, 1);
  grid->attach(exact_scroll_, 1, 7, 1, 1);
  grid->attach(strip_, 0, 8, 2, 1);
  auto* apply = Gtk::manage(new Gtk::Button("Use these bits"));
  apply->set_halign(Gtk::ALIGN_START);
  apply->signal_clicked().connect([this] { this->apply(); });
  grid->attach(*apply, 0, 9, 2, 1);
  add(*grid);

  auto restrip = [this] {
    if (updating_) return;
    const int width = f64_.get_active() ? 64 : 32;
    strip_.set_fields(sign_.get_active() ? 1 : 0, width == 32 ? 8 : 11, width == 32 ? 23 : 52);
  };
  f32_.signal_toggled().connect([this] {
    if (updating_) return;
    if (have_shown_) refresh_fields();
    else {
      const int width = f64_.get_active() ? 64 : 32;
      strip_.set_fields(sign_.get_active() ? 1 : 0, width == 32 ? 8 : 11, width == 32 ? 23 : 52);
    }
  });
  sign_.signal_toggled().connect(restrip);
  unbiased_.signal_activate().connect([this] {
    if (updating_ || unbiased_.get_text() == "—") return;
    try {
      const int width = f64_.get_active() ? 64 : 32;
      const int bias = width == 32 ? 127 : 1023;
      const long long unbiased = std::stoll(trim_copy(unbiased_.get_text()), nullptr, 0);
      exponent_.set_text(std::to_string(unbiased + bias));
    } catch (...) {
    }
  });
  show_all_children();
}

bool FloatWindow::on_delete_event(GdkEventAny*) {
  hide();
  return true;
}

void FloatWindow::show_value(const Value& value, int bits, bool signed_mode) {
  (void)bits;
  (void)signed_mode;
  shown_ = value;
  have_shown_ = true;
  refresh_fields();
}

void FloatWindow::set_float64(bool on) {
  if (on) f64_.set_active(true);
  else f32_.set_active(true);
  if (have_shown_) refresh_fields();
}

void FloatWindow::refresh_fields() {
  const int width = f64_.get_active() ? 64 : 32;
  const std::uint64_t bits = ieee_bits_from_value(shown_, width);
  const IeeeView view = decode_ieee(bits, width);
  updating_ = true;
  sign_.set_active(view.sign != 0);
  exponent_.set_text(std::to_string(view.exponent));
  const bool special = view.kind == "infinite" || view.kind == "nan";
  if (special) unbiased_.set_text("—");
  else unbiased_.set_text(std::to_string(static_cast<long long>(view.exponent) - view.bias));
  unbiased_.set_sensitive(!special);
  char buf[32];
  std::snprintf(buf, sizeof(buf), "0x%llX", static_cast<unsigned long long>(view.mantissa));
  mantissa_.set_text(buf);
  kind_.set_text(class_name(view.kind));
  value_.set_text(compact_value_text(view, bits));
  exact_.set_text(view.exact.empty() ? "—" : view.exact);
  strip_.set_fields(view.sign, view.exp_bits, view.mant_bits);
  updating_ = false;
}

void FloatWindow::apply() {
  if (updating_) return;
  const int width = f64_.get_active() ? 64 : 32;
  const int exp_bits = width == 32 ? 8 : 11;
  const int mant_bits = width == 32 ? 23 : 52;
  std::uint64_t exp = 0;
  std::uint64_t mant = 0;
  try {
    exp = std::stoull(trim_copy(exponent_.get_text()), nullptr, 0);
    const std::string mant_text = trim_copy(mantissa_.get_text());
    mant = std::stoull(mant_text.empty() ? "0" : mant_text, nullptr, 0);
  } catch (...) {
    return;
  }
  const std::uint64_t exp_mask = exp_bits >= 63 ? ~0ULL : ((1ULL << exp_bits) - 1);
  const std::uint64_t mant_mask = mant_bits >= 63 ? ~0ULL : ((1ULL << mant_bits) - 1);
  const std::uint64_t bits = encode_ieee(sign_.get_active() ? 1 : 0, exp & exp_mask, mant & mant_mask, width);
  signal_literal.emit(hex_word(bits, width));
}

AsciiWindow::AsciiWindow(Gtk::Window& parent) {
  set_title("Character Table");
  place(*this, parent, 620, 300, 36, 24);
  code_.set_placeholder_text("65, U+00A3, or 'A'");
  code_.set_hexpand(true);
  code_info_.set_xalign(0);
  code_info_.set_selectable(true);
  auto* lookup_row = Gtk::manage(new Gtk::Box(Gtk::ORIENTATION_HORIZONTAL, 6));
  lookup_row->pack_start(code_, Gtk::PACK_EXPAND_WIDGET);
  auto* insert = Gtk::manage(new Gtk::Button("Insert"));
  lookup_row->pack_start(*insert, Gtk::PACK_SHRINK);
  auto* grid = Gtk::manage(new Gtk::Grid());
  grid->set_hexpand(true);
  grid->set_column_spacing(2);
  grid->set_row_spacing(2);
  for (int col = 0; col < 16; ++col) {
    char buf[4];
    std::snprintf(buf, sizeof(buf), "%X", col);
    auto* head = Gtk::manage(new Gtk::Label(buf));
    head->get_style_context()->add_class("bit-index");
    head->set_hexpand(true);
    grid->attach(*head, col + 1, 0, 1, 1);
  }
  for (int cp = 32; cp < 127; ++cp) {
    const int col = cp % 16;
    const int row = cp / 16;
    if (col == 0) {
      char buf[8];
      std::snprintf(buf, sizeof(buf), "%X_", row);
      auto* side = Gtk::manage(new Gtk::Label(buf));
      side->get_style_context()->add_class("bit-index");
      side->set_xalign(1);
      grid->attach(*side, 0, row - 1, 1, 1);
    }
    std::string label(1, static_cast<char>(cp));
    auto* button = Gtk::manage(new Gtk::Button(label));
    button->get_style_context()->add_class("ascii-cell");
    button->set_hexpand(true);
    button->set_can_focus(false);
    const char* name = ascii_name(static_cast<std::uint32_t>(cp));
    char tip[96];
    std::snprintf(tip, sizeof(tip), "U+%04X  %s  (%d)", cp, name ? name : label.c_str(), cp);
    button->set_tooltip_text(tip);
    const int point = cp;
    button->signal_clicked().connect([this, point] {
      code_.set_text(std::to_string(point));
      lookup();
      signal_insert.emit(utf8_from_codepoint(static_cast<std::uint32_t>(point)));
    });
    grid->attach(*button, col + 1, row - 1, 1, 1);
  }
  auto* box = Gtk::manage(new Gtk::Box(Gtk::ORIENTATION_VERTICAL, 6));
  box->set_margin_start(10);
  box->set_margin_end(10);
  box->set_margin_top(10);
  box->set_margin_bottom(10);
  box->pack_start(*lookup_row, Gtk::PACK_SHRINK);
  box->pack_start(code_info_, Gtk::PACK_SHRINK);
  box->pack_start(*grid, Gtk::PACK_SHRINK);
  add(*box);
  code_.signal_changed().connect([this] { lookup(); });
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
  show_all_children();
}

bool AsciiWindow::on_delete_event(GdkEventAny*) {
  hide();
  return true;
}

void AsciiWindow::lookup() {
  std::uint32_t cp = 0;
  if (!parse_codepoint(code_.get_text(), cp)) {
    code_info_.set_text("Enter a code point");
    return;
  }
  const char* name = ascii_name(cp);
  char buf[16];
  std::snprintf(buf, sizeof(buf), "U+%04X", cp);
  std::string text = buf;
  if (name) text += std::string("  ") + name;
  else if (cp >= 32 && cp != 127) text += "  " + utf8_from_codepoint(cp);
  code_info_.set_text(text);
}

void AsciiWindow::show_value(const Value& value, int bits, bool signed_mode) {
  const int width = bits < 8 ? 8 : bits;
  mpz_class shown = low_bits(value, width);
  if (signed_mode && width > 0 && mpz_tstbit(shown.get_mpz_t(), width - 1)) {
    mpz_class mod;
    mpz_ui_pow_ui(mod.get_mpz_t(), 2, static_cast<unsigned long>(width));
    shown -= mod;
  }
  if (shown < 0) {
    code_.set_text("");
    code_info_.set_text("Negative signed value (not a Unicode character)");
    return;
  }
  if (shown > 0x10FFFF) {
    code_.set_text("");
    code_info_.set_text("Out of Unicode range");
    return;
  }
  const auto cp = static_cast<std::uint32_t>(shown.get_ui());
  code_.set_text(std::to_string(cp));
}

FieldWindow::FieldWindow(Gtk::Window& parent) {
  set_title("Bitfield Editor");
  place(*this, parent, 460, 340, 64, 40);
  store_ = Gtk::ListStore::create(columns_);
  view_.set_model(store_);
  view_.append_column("Name", columns_.name);
  view_.append_column("Bits", columns_.bits);
  auto* value_cell = Gtk::manage(new Gtk::CellRendererText());
  value_cell->property_editable() = true;
  value_cell->signal_edited().connect([this](const Glib::ustring& path, const Glib::ustring& text) {
    if (updating_) return;
    auto row = store_->get_iter(path);
    if (!row) return;
    const int lo = (*row)[columns_.lo];
    const int hi = (*row)[columns_.hi];
    try {
      const std::string raw = trim_copy(text.raw());
      const auto split = raw.find(' ');
      const std::string token = split == std::string::npos ? raw : raw.substr(0, split);
      mpz_class edited(token.empty() ? "0" : token, 0);
      word_ = insert_field(word_, lo, hi, edited, width_);
      refresh();
      push();
    } catch (...) {
    }
  });
  view_.append_column("Value", *value_cell);
  if (auto* column = view_.get_column(2)) {
    column->add_attribute(value_cell->property_text(), columns_.value);
    column->set_expand(true);
  }
  for (int i = 0; i < 3; ++i) {
    if (auto* column = view_.get_column(i)) column->set_resizable(true);
  }
  view_.set_hexpand(true);
  view_.set_vexpand(true);
  add_.set_placeholder_text("name lo:hi");
  add_.set_hexpand(true);
  auto* add_btn = Gtk::manage(new Gtk::Button("Add"));
  auto* remove = Gtk::manage(new Gtk::Button("Remove"));
  add_btn->signal_clicked().connect([this] {
    const std::string text = trim_copy(add_.get_text());
    const auto sp = text.find(' ');
    const auto colon = text.find(':');
    if (sp == std::string::npos || colon == std::string::npos || colon < sp) {
      hint_.set_text("Use name lo:hi");
      return;
    }
    try {
      const int hi = std::stoi(text.substr(sp + 1, colon - sp - 1));
      const int lo = std::stoi(text.substr(colon + 1));
      if (!try_add_field(text.substr(0, sp), lo, hi)) return;
      add_.set_text("");
      hint_.set_text("");
      refresh();
    } catch (...) {
      hint_.set_text("Use name lo:hi");
    }
  });
  remove->signal_clicked().connect([this] {
    auto row = view_.get_selection()->get_selected();
    if (!row) return;
    store_->erase(row);
    refresh();
  });
  auto* buttons = Gtk::manage(new Gtk::Box(Gtk::ORIENTATION_HORIZONTAL, 6));
  buttons->pack_start(add_, Gtk::PACK_EXPAND_WIDGET);
  buttons->pack_start(*add_btn, Gtk::PACK_SHRINK);
  buttons->pack_start(*remove, Gtk::PACK_SHRINK);
  auto* scroll = Gtk::manage(new Gtk::ScrolledWindow());
  scroll_ = scroll;
  scroll->set_policy(Gtk::POLICY_NEVER, Gtk::POLICY_AUTOMATIC);
  scroll->set_shadow_type(Gtk::SHADOW_IN);
  scroll->add(view_);
  hint_.set_xalign(0);
  hint_.set_line_wrap(true);
  auto* box = Gtk::manage(new Gtk::Box(Gtk::ORIENTATION_VERTICAL, 6));
  box->set_margin_start(10);
  box->set_margin_end(10);
  box->set_margin_top(10);
  box->set_margin_bottom(10);
  box->pack_start(*scroll, Gtk::PACK_EXPAND_WIDGET);
  box->pack_start(*buttons, Gtk::PACK_SHRINK);
  box->pack_start(hint_, Gtk::PACK_SHRINK);
  add(*box);
  show_all_children();
}

bool FieldWindow::on_delete_event(GdkEventAny*) {
  hide();
  return true;
}

bool FieldWindow::add_field(const std::string& name, int lo, int hi) {
  if (hi < lo) std::swap(lo, hi);
  auto row = *(store_->append());
  row[columns_.name] = name;
  row[columns_.lo] = lo;
  row[columns_.hi] = hi;
  row[columns_.bits] = std::to_string(hi) + ":" + std::to_string(lo);
  row[columns_.value] = "0";
  return true;
}

bool FieldWindow::try_add_field(const std::string& name, int lo, int hi) {
  if (hi < lo) std::swap(lo, hi);
  const int width = width_ > 0 ? width_ : 8;
  if (lo < 0 || hi < 0 || lo >= width || hi >= width) {
    hint_.set_text("Bit indexes must be between 0 and " + std::to_string(width - 1));
    return false;
  }
  hint_.set_text("");
  add_field(name, lo, hi);
  fit_to_rows();
  return true;
}

int FieldWindow::row_count() const {
  return store_ ? static_cast<int>(store_->children().size()) : 0;
}

bool FieldWindow::field_at(int index, std::string& name, int& lo, int& hi) const {
  if (!store_ || index < 0 || index >= row_count()) return false;
  int i = 0;
  for (const auto& row : store_->children()) {
    if (i == index) {
      name = Glib::ustring(row[columns_.name]).raw();
      lo = row[columns_.lo];
      hi = row[columns_.hi];
      return true;
    }
    ++i;
  }
  return false;
}

bool FieldWindow::value_text(int index, std::string& value) const {
  if (!store_ || index < 0 || index >= row_count()) return false;
  int i = 0;
  for (const auto& row : store_->children()) {
    if (i == index) {
      value = Glib::ustring(row[columns_.value]).raw();
      return true;
    }
    ++i;
  }
  return false;
}

bool FieldWindow::is_default_byte(const std::string& name, int lo, int hi, int width) const {
  if (lo < 0 || width <= 0 || lo % 8 != 0) return false;
  const int expect_hi = lo + 7 < width ? lo + 7 : width - 1;
  return hi == expect_hi && name == "byte" + std::to_string(lo / 8);
}

void FieldWindow::rebuild_defaults(int width) {
  for (int lo = 0; lo < width; lo += 8) {
    const int hi = lo + 7 < width ? lo + 7 : width - 1;
    add_field("byte" + std::to_string(lo / 8), lo, hi);
  }
}

void FieldWindow::fit_to_rows() {
  const int rows = std::max(row_count(), 1);
  int height = 108 + rows * 28;
  if (height < 180) height = 180;
  if (height > 520) height = 520;
  set_default_size(460, height);
  if (get_mapped()) resize(460, height);
}

bool FieldWindow::rows_fit() const {
  if (!scroll_) return false;
  const auto adj = scroll_->get_vadjustment();
  if (!adj) return false;
  return adj->get_upper() <= adj->get_page_size() + 1.0;
}

void FieldWindow::show_value(const Value& value, int bits, bool signed_mode) {
  signed_mode_ = signed_mode;
  const int width = bits < 8 ? 8 : bits;
  if (row_count() == 0) {
    rebuild_defaults(width);
  } else if (width != width_) {
    struct Keep {
      std::string name;
      int lo = 0;
      int hi = 0;
    };
    std::vector<Keep> custom;
    for (const auto& row : store_->children()) {
      const std::string name = Glib::ustring(row[columns_.name]).raw();
      const int lo = row[columns_.lo];
      const int hi = row[columns_.hi];
      if (is_default_byte(name, lo, hi, width_)) continue;
      if (lo < 0 || hi < 0 || lo >= width || hi >= width) continue;
      custom.push_back(Keep{name, lo, hi});
    }
    store_->clear();
    rebuild_defaults(width);
    for (const Keep& field : custom) add_field(field.name, field.lo, field.hi);
  }
  width_ = width;
  word_ = low_bits(value, width_);
  refresh();
  fit_to_rows();
}

void FieldWindow::refresh() {
  updating_ = true;
  for (auto row : store_->children()) {
    const int lo = row[columns_.lo];
    const int hi = row[columns_.hi];
    const mpz_class v = extract_field(word_, lo, hi);
    mpz_class shown = v;
    const int field_bits = hi - lo + 1;
    // A full-width field in Signed mode is a two's-complement integer, so
    // BYTE 0xFF reads as -1 instead of 255.
    if (signed_mode_ && lo == 0 && hi == width_ - 1 && field_bits > 0 &&
        mpz_tstbit(v.get_mpz_t(), static_cast<mp_bitcnt_t>(field_bits - 1))) {
      mpz_class mod;
      mpz_ui_pow_ui(mod.get_mpz_t(), 2, static_cast<unsigned long>(field_bits));
      shown = v - mod;
    }
    char buf[64];
    std::snprintf(buf, sizeof(buf), "0x%s    %s", v.get_str(16).c_str(), shown.get_str(10).c_str());
    for (char* p = buf; *p; ++p) {
      if (*p >= 'a' && *p <= 'f') *p = static_cast<char>(*p - 'a' + 'A');
    }
    row[columns_.value] = buf;
  }
  updating_ = false;
}

void FieldWindow::push() {
  signal_literal.emit(hex_word(low64(word_), width_ <= 32 ? 32 : 64));
}

}  // namespace lc

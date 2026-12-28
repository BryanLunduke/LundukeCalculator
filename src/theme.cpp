// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 LCOS <lcos@lunduke.com>

#include "theme.hpp"

#include <gdkmm/screen.h>
#include <glib.h>
#include <gtkmm/label.h>
#include <gtkmm/stylecontext.h>
#include <pangomm/fontdescription.h>
#include <pangomm/layout.h>

#include <algorithm>
#include <cmath>

namespace lc {

namespace {

Rgb rgb(int r, int g, int b) {
  return Rgb{r / 255.0, g / 255.0, b / 255.0};
}

Rgb darken(Rgb c, double t) {
  return Rgb{c.r * (1.0 - t), c.g * (1.0 - t), c.b * (1.0 - t)};
}

Rgb lighten(Rgb c, double t) {
  return Rgb{c.r + (1.0 - c.r) * t, c.g + (1.0 - c.g) * t, c.b + (1.0 - c.b) * t};
}

KeyPaint keys(Rgb face, Rgb label, Rgb skirt) {
  KeyPaint k;
  k.face = face;
  k.face_hi = lighten(face, 0.16);
  k.face_lo = darken(face, 0.12);
  k.skirt = skirt;
  k.label = label;
  k.highlight = lighten(face, 0.38);
  return k;
}

Palette make_classic() {
  Palette p;
  p.id = ChassisTheme::Classic;
  p.chassis = rgb(0x28, 0x2A, 0x2D);
  p.chassis_hi = rgb(0x34, 0x36, 0x3A);
  p.chassis_lo = rgb(0x1B, 0x1C, 0x1E);
  p.silk = rgb(0x8D, 0x88, 0x80);
  p.solar = rgb(0x6F, 0x43, 0x2B);
  p.solar_hi = rgb(0x95, 0x68, 0x4B);
  p.lcd_bezel = rgb(0x12, 0x13, 0x14);
  p.glass = rgb(0xC3, 0xCE, 0xB2);
  p.ink = rgb(0x1E, 0x24, 0x18);
  p.ghost = darken(p.glass, 0.06);
  p.ink_shadow = rgb(0x6A, 0x74, 0x5C);
  p.glass_shade = rgb(0x8E, 0x99, 0x82);
  p.glass_lip = rgb(0xE4, 0xEB, 0xD4);
  p.solar_cells = 5;
  p.show_silk = true;
  p.number = keys(rgb(0x3E, 0x41, 0x47), rgb(0xE6, 0xE4, 0xDE), rgb(0x1F, 0x21, 0x24));
  p.op = keys(rgb(0x82, 0x7D, 0x75), rgb(0x2A, 0x28, 0x24), rgb(0x4F, 0x4B, 0x45));
  p.clear = keys(rgb(0xC9, 0x62, 0x36), rgb(0xFF, 0xF4, 0xEA), rgb(0x78, 0x30, 0x18));
  p.equals = keys(rgb(0x26, 0x74, 0x71), rgb(0xF2, 0xFB, 0xF8), rgb(0x10, 0x38, 0x38));
  p.prog_fg = rgb(0xE4, 0xE0, 0xD6);
  p.prog_bg = rgb(0x22, 0x24, 0x27);
  p.prog_sel_bg = rgb(0x26, 0x74, 0x71);
  p.prog_sel_fg = rgb(0xF2, 0xFB, 0xF8);
  return p;
}

Palette make_braun() {
  Palette p;
  p.id = ChassisTheme::Braun;
  p.chassis = rgb(0xDA, 0xD8, 0xD2);
  p.chassis_hi = rgb(0xE6, 0xE4, 0xDE);
  p.chassis_lo = rgb(0xC4, 0xC1, 0xBA);
  p.silk = rgb(0x6A, 0x68, 0x62);
  p.solar = rgb(0x6F, 0x43, 0x2B);
  p.solar_hi = rgb(0x95, 0x68, 0x4B);
  p.lcd_bezel = rgb(0x3A, 0x3A, 0x38);
  p.glass = rgb(0xC3, 0xCE, 0xB2);
  p.ink = rgb(0x1E, 0x24, 0x18);
  p.ghost = darken(p.glass, 0.06);
  p.ink_shadow = rgb(0x6A, 0x74, 0x5C);
  p.glass_shade = rgb(0x8E, 0x99, 0x82);
  p.glass_lip = rgb(0xE4, 0xEB, 0xD4);
  p.solar_cells = 0;
  p.show_silk = false;
  p.number = keys(rgb(0x2F, 0x2F, 0x31), rgb(0xF0, 0xEE, 0xE8), rgb(0x14, 0x14, 0x16));
  p.op = keys(rgb(0xB1, 0xAF, 0xA9), rgb(0x2C, 0x2C, 0x2A), rgb(0x7A, 0x78, 0x72));
  p.clear = keys(rgb(0xD7, 0x66, 0x32), rgb(0xFF, 0xF6, 0xEE), rgb(0x88, 0x38, 0x10));
  p.equals = keys(rgb(0xE9, 0xB6, 0x26), rgb(0x2A, 0x24, 0x10), rgb(0xA0, 0x78, 0x08));
  p.prog_fg = rgb(0x2A, 0x2A, 0x28);
  p.prog_bg = rgb(0xEE, 0xEC, 0xE6);
  p.prog_sel_bg = rgb(0xC8, 0xC4, 0xB8);
  p.prog_sel_fg = rgb(0x1A, 0x1A, 0x18);
  return p;
}

Palette make_amber() {
  Palette p;
  p.id = ChassisTheme::Amber;
  p.chassis = rgb(0x48, 0x47, 0x43);
  p.chassis_hi = rgb(0x56, 0x54, 0x4E);
  p.chassis_lo = rgb(0x32, 0x31, 0x2E);
  p.silk = rgb(0xAF, 0xA9, 0x99);
  p.solar = rgb(0x6F, 0x43, 0x2B);
  p.solar_hi = rgb(0x95, 0x68, 0x4B);
  p.lcd_bezel = rgb(0x0E, 0x0D, 0x0D);
  p.glass = rgb(0xE1, 0xB7, 0x61);
  p.ink = rgb(0x3B, 0x28, 0x11);
  p.ghost = darken(p.glass, 0.06);
  p.ink_shadow = rgb(0x8A, 0x62, 0x28);
  p.glass_shade = rgb(0xB0, 0x84, 0x38);
  p.glass_lip = rgb(0xF0, 0xD4, 0x88);
  p.solar_cells = 4;
  p.show_silk = true;
  p.number = keys(rgb(0xE1, 0xDA, 0xC7), rgb(0x2C, 0x28, 0x20), rgb(0x9C, 0x94, 0x82));
  p.op = keys(rgb(0x4D, 0x4B, 0x46), rgb(0xF0, 0xEA, 0xDC), rgb(0x2A, 0x28, 0x26));
  p.clear = keys(rgb(0xD0, 0x4D, 0x2B), rgb(0xFF, 0xF4, 0xEC), rgb(0x78, 0x20, 0x10));
  p.equals = keys(rgb(0x23, 0x50, 0x66), rgb(0xF2, 0xF6, 0xF8), rgb(0x10, 0x28, 0x30));
  p.prog_fg = rgb(0xF0, 0xEA, 0xDC);
  p.prog_bg = rgb(0x3A, 0x39, 0x35);
  p.prog_sel_bg = rgb(0x23, 0x50, 0x66);
  p.prog_sel_fg = rgb(0xF2, 0xF6, 0xF8);
  return p;
}

const Palette kClassic = make_classic();
const Palette kBraun = make_braun();
const Palette kAmber = make_amber();
ChassisTheme g_theme = ChassisTheme::Classic;
Glib::RefPtr<Gtk::CssProvider> g_css;

void round_rect(const Cairo::RefPtr<Cairo::Context>& cr, double x, double y, double w, double h, double r) {
  if (r < 1) r = 1;
  if (r * 2 > w) r = w / 2;
  if (r * 2 > h) r = h / 2;
  cr->begin_new_path();
  cr->arc(x + w - r, y + r, r, -G_PI_2, 0);
  cr->arc(x + w - r, y + h - r, r, 0, G_PI_2);
  cr->arc(x + r, y + h - r, r, G_PI_2, G_PI);
  cr->arc(x + r, y + r, r, G_PI, 3 * G_PI_2);
  cr->close_path();
}

const KeyPaint& paint_for(KeyRole role) {
  const Palette& p = palette();
  if (role == KeyRole::Clear) return p.clear;
  if (role == KeyRole::Equals) return p.equals;
  if (role == KeyRole::Operator) return p.op;
  return p.number;
}

std::string hex(Rgb c) {
  auto ch = [](double v) {
    int n = static_cast<int>(std::lround(v * 255.0));
    if (n < 0) n = 0;
    if (n > 255) n = 255;
    const char* d = "0123456789ABCDEF";
    std::string s;
    s.push_back(d[n / 16]);
    s.push_back(d[n % 16]);
    return s;
  };
  return "#" + ch(c.r) + ch(c.g) + ch(c.b);
}

}  // namespace

int clamp_theme(int value) {
  if (value == 1 || value == 2) return value;
  return 0;
}

ChassisTheme theme_from_int(int value) {
  return static_cast<ChassisTheme>(clamp_theme(value));
}

const Palette& palette_for(ChassisTheme theme) {
  if (theme == ChassisTheme::Braun) return kBraun;
  if (theme == ChassisTheme::Amber) return kAmber;
  return kClassic;
}

const Palette& palette() { return palette_for(g_theme); }

void set_theme(ChassisTheme theme) { g_theme = theme_from_int(static_cast<int>(theme)); }

ChassisTheme current_theme() { return g_theme; }

KeyRole role_for_label(const Glib::ustring& label) {
  if (label == "CE" || label == "BS" || label == "CLx" || label == "CLST") return KeyRole::Clear;
  if (label == "=" || label == "ENTER") return KeyRole::Equals;
  // The decimal point belongs with the number pad. Scientific "e" is a
  // constant, like pi, and must not pick up the hex-digit number style.
  if (label == ".") return KeyRole::Number;
  if (label.size() == 1) {
    const gunichar ch = label[0];
    if ((ch >= '0' && ch <= '9') || (ch >= 'A' && ch <= 'F')) {
      return KeyRole::Number;
    }
  }
  return KeyRole::Operator;
}

void paint_chassis(const Cairo::RefPtr<Cairo::Context>& cr, int w, int h) {
  const Palette& p = palette();
  auto grad = Cairo::LinearGradient::create(0, 0, 0, h);
  grad->add_color_stop_rgb(0, p.chassis_hi.r, p.chassis_hi.g, p.chassis_hi.b);
  grad->add_color_stop_rgb(0.08, p.chassis.r, p.chassis.g, p.chassis.b);
  grad->add_color_stop_rgb(1, p.chassis_lo.r, p.chassis_lo.g, p.chassis_lo.b);
  cr->set_source(grad);
  cr->rectangle(0, 0, w, h);
  cr->fill();
}

void paint_keycap(Gtk::Button& button, const Cairo::RefPtr<Cairo::Context>& cr, KeyRole role) {
  const Gtk::Allocation alloc = button.get_allocation();
  const int w = std::max(1, alloc.get_width());
  const int h = std::max(1, alloc.get_height());
  const KeyPaint& key = paint_for(role);
  const bool pressed = (button.get_state_flags() & Gtk::STATE_FLAG_ACTIVE) != 0;
  const bool hover = (button.get_state_flags() & Gtk::STATE_FLAG_PRELIGHT) != 0;
  const bool sensitive = button.get_sensitive();
  const int sink = pressed ? 2 : 0;
  const double radius = std::min(7.0, std::min(w, h) / 5.0);
  const double skirt = pressed ? 2.0 : 4.0;

  paint_chassis(cr, w, h);

  cr->set_source_rgba(0, 0, 0, sensitive ? 0.28 : 0.12);
  round_rect(cr, 1.0, 1.0 + skirt, w - 2.0, h - 2.0 - skirt, radius);
  cr->fill();

  const double x = 1.0;
  const double y = 1.0 + sink;
  const double bw = w - 2.0;
  const double bh = std::max(4.0, h - 2.0 - skirt);
  round_rect(cr, x, y + skirt - 1.0, bw, bh, radius);
  cr->set_source_rgb(key.skirt.r, key.skirt.g, key.skirt.b);
  cr->fill();

  auto grad = Cairo::LinearGradient::create(0, y, 0, y + bh);
  Rgb top = hover ? lighten(key.face_hi, 0.06) : key.face_hi;
  Rgb bot = key.face_lo;
  if (!sensitive) {
    top = lighten(top, 0.25);
    bot = lighten(bot, 0.25);
  }
  grad->add_color_stop_rgb(0, top.r, top.g, top.b);
  grad->add_color_stop_rgb(0.45, key.face.r, key.face.g, key.face.b);
  grad->add_color_stop_rgb(1, bot.r, bot.g, bot.b);
  round_rect(cr, x, y, bw, bh, radius);
  cr->set_source(grad);
  cr->fill();

  cr->set_source_rgba(key.highlight.r, key.highlight.g, key.highlight.b, pressed ? 0.18 : 0.55);
  cr->set_line_width(1.0);
  round_rect(cr, x + 1.0, y + 1.0, bw - 2.0, bh - 2.0, std::max(1.0, radius - 1.0));
  cr->stroke();

  Glib::ustring text = button.get_label();
  if (text.empty()) {
    if (auto* label = dynamic_cast<Gtk::Label*>(button.get_child())) text = label->get_text();
  }
  Rgb label = key.label;
  if (!sensitive) label = lighten(darken(label, 0.2), 0.35);
  if (text == "√") {
    // Pango's radical is missing or looks like a check mark in the UI fonts.
    // Draw a small retro radical in the same ink as the other key labels.
    cr->set_source_rgb(label.r, label.g, label.b);
    cr->set_line_width(std::max(1.6, std::min(w, h) / 14.0));
    cr->set_line_cap(Cairo::LINE_CAP_SQUARE);
    cr->set_line_join(Cairo::LINE_JOIN_MITER);
    const double cx = w / 2.0;
    const double cy = y + bh / 2.0;
    const double s = std::min(static_cast<double>(w), bh) * 0.28;
    cr->move_to(cx - s * 1.15, cy + s * 0.15);
    cr->line_to(cx - s * 0.55, cy + s * 0.85);
    cr->line_to(cx - s * 0.05, cy - s * 0.95);
    cr->line_to(cx + s * 1.25, cy - s * 0.95);
    cr->stroke();
    return;
  }
  auto layout = button.create_pango_layout(text);
  Pango::FontDescription font = button.get_style_context()->get_font();
  font.set_weight(Pango::WEIGHT_BOLD);
  layout->set_font_description(font);
  int tw = 0;
  int th = 0;
  layout->get_pixel_size(tw, th);
  const double tx = (w - tw) / 2.0;
  const double ty = y + (bh - th) / 2.0;
  cr->set_source_rgb(label.r, label.g, label.b);
  cr->move_to(tx, ty);
  layout->show_in_cairo_context(cr);
}

Glib::ustring theme_css() {
  const Palette& p = palette();
  const std::string fg = hex(p.prog_fg);
  const std::string bg = hex(p.prog_bg);
  const std::string sel = hex(p.prog_sel_bg);
  const std::string selfg = hex(p.prog_sel_fg);
  const std::string chassis = hex(p.chassis);
  Glib::ustring css;
  css += "button.key { font-weight: bold; padding: 0; min-width: 0; background: none; border: none; box-shadow: none; }\n";
  css += "button.key:hover, button.key:active { background: none; box-shadow: none; }\n";
  css += "button.key-basic { font-size: 13pt; min-height: 32px; min-width: 0; }\n";
  css += "button.key-sci { font-size: 9pt; min-height: 22px; min-width: 0; }\n";
  css += "button.key-prog { font-size: 10pt; min-height: 28px; min-width: 0; padding: 0; margin: 0; border-width: 0; }\n";
  css += "button.key-prpn { font-size: 8.5pt; min-height: 18px; min-width: 0; padding: 0; margin: 0; border-width: 0; }\n";
  css += "button.bitcell {\n"
         "  font-family: \"DejaVu Sans Mono\", monospace;\n"
         "  font-size: 9pt;\n"
         "  min-width: 0;\n"
         "  min-height: 17px;\n"
         "  padding: 0;\n"
         "  margin: 0;\n"
         "  border-width: 1px;\n"
         "  color: " +
         fg + ";\n"
         "  background-image: none;\n"
         "  background-color: " +
         bg + ";\n"
         "}\n";
  css += "button.bitcell:checked { background-color: " + sel + "; color: " + selfg + "; }\n";
  css += "button.ascii-cell { font-size: 11pt; min-width: 22px; min-height: 24px; padding: 0; }\n";
  css += "label.bit-index { font-family: \"DejaVu Sans Mono\", monospace; font-size: 7pt; color: " + fg + "; }\n";
  css += "label.base-name { font-weight: bold; color: " + fg + "; }\n";
  css += "label.mono { font-family: \"DejaVu Sans Mono\", monospace; font-size: 9pt; color: " + fg + "; }\n";
  css += "button.word-size { min-width: 0; padding: 1px 6px; font-size: 9pt; color: " + fg +
         "; background-image: none; background-color: " + bg + "; }\n";
  css += "button.word-size:checked { background-color: " + sel + "; color: " + selfg + "; }\n";
  css += ".face-panel { background-color: " + chassis + "; }\n";
  css += ".face-panel label { color: " + fg + "; }\n";
  css += ".face-panel frame { background-color: " + bg + "; }\n";
  css += ".face-panel radiobutton, .face-panel checkbutton, .face-panel button.word-size { color: " + fg +
         "; }\n";
  css += ".face-panel button.word-size { background-image: none; background-color: " + bg + "; color: " + fg +
         "; }\n";
  css += ".face-panel button.word-size:checked { background-color: " + sel + "; color: " + selfg + "; }\n";
  css += ".base-selected, .base-selected label { background-color: " + sel + "; color: " + selfg + "; }\n";
  css += "entry.lcd-input {\n"
         "  opacity: 0; min-height: 1px; padding: 0; margin: 0; border: none;\n"
         "  background: none; color: transparent; caret-color: transparent; box-shadow: none;\n"
         "}\n";
  return css;
}

bool g_css_installed = false;
int g_css_provider_adds = 0;

void install_theme_css() {
  if (!g_css) g_css = Gtk::CssProvider::create();
  try {
    g_css->load_from_data(theme_css());
    // One screen provider is enough. Later faceplate changes only reload the CSS.
    if (!g_css_installed && Gdk::Screen::get_default()) {
      Gtk::StyleContext::add_provider_for_screen(Gdk::Screen::get_default(), g_css,
                                                 GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
      g_css_installed = true;
      ++g_css_provider_adds;
    }
  } catch (const Glib::Error&) {
  }
}

int theme_css_provider_adds() { return g_css_provider_adds; }

}  // namespace lc

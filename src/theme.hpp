// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 LCOS <lcos@lunduke.com>

#pragma once

#include <gtkmm/button.h>
#include <gtkmm/cssprovider.h>

#include <cairomm/context.h>
#include <glibmm/refptr.h>

namespace lc {

enum class ChassisTheme { Classic = 0, Braun = 1, Amber = 2 };

enum class KeyRole { Number, Operator, Clear, Equals };

struct Rgb {
  double r = 0;
  double g = 0;
  double b = 0;
};

struct KeyPaint {
  Rgb face;
  Rgb face_hi;
  Rgb face_lo;
  Rgb skirt;
  Rgb label;
  Rgb highlight;
};

struct Palette {
  ChassisTheme id = ChassisTheme::Classic;
  Rgb chassis;
  Rgb chassis_hi;
  Rgb chassis_lo;
  Rgb silk;
  Rgb solar;
  Rgb solar_hi;
  Rgb lcd_bezel;
  Rgb glass;
  Rgb ink;
  Rgb ghost;
  Rgb ink_shadow;
  Rgb glass_shade;
  Rgb glass_lip;
  int solar_cells = 5;
  bool show_silk = true;
  KeyPaint number;
  KeyPaint op;
  KeyPaint clear;
  KeyPaint equals;
  Rgb prog_fg;
  Rgb prog_bg;
  Rgb prog_sel_bg;
  Rgb prog_sel_fg;
};

int clamp_theme(int value);
ChassisTheme theme_from_int(int value);
const Palette& palette();
const Palette& palette_for(ChassisTheme theme);
void set_theme(ChassisTheme theme);
ChassisTheme current_theme();

KeyRole role_for_label(const Glib::ustring& label);
void paint_keycap(Gtk::Button& button, const Cairo::RefPtr<Cairo::Context>& cr, KeyRole role);
void paint_chassis(const Cairo::RefPtr<Cairo::Context>& cr, int w, int h);
Glib::ustring theme_css();
void install_theme_css();
int theme_css_provider_adds();

}  // namespace lc

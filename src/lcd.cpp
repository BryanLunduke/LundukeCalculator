// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 LCOS <lcos@lunduke.com>

#include "lcd.hpp"

#include "lcdfont.hpp"

#include <gdkmm/rgba.h>
#include <glibmm/main.h>

#include <glib.h>

#include <algorithm>
#include <cstdint>
#include <string>
#include <vector>

namespace lc {

namespace {

constexpr int kCols = 5;
constexpr int kRows = 7;
constexpr int kAdvance = 6;
constexpr int kBezel = 4;

struct Rgb {
  double r;
  double g;
  double b;
};

constexpr Rgb kGlass{0xC3 / 255.0, 0xCE / 255.0, 0xB2 / 255.0};
constexpr Rgb kInk{0x1E / 255.0, 0x24 / 255.0, 0x18 / 255.0};
constexpr Rgb kGrid{0xAE / 255.0, 0xB9 / 255.0, 0x9E / 255.0};
constexpr Rgb kShade{0x8E / 255.0, 0x99 / 255.0, 0x82 / 255.0};

unsigned map_char(gunichar ch) {
  if (ch == 0x2212 || ch == 0x2013 || ch == 0x2014) return '-';
  if (ch == 0x00D7) return 'x';
  if (ch == 0x00F7) return '/';
  if (ch == 0x00B0) return 'o';
  if (ch == 0x00B5 || ch == 0x03BC) return 'u';
  if (ch == 0x00B2) return '2';
  if (ch == 0x00B3) return '3';
  if (ch >= 32 && ch <= 126) return ch;
  return '?';
}

std::vector<unsigned> codes_of(const Glib::ustring& text) {
  std::vector<unsigned> out;
  out.reserve(text.size());
  for (Glib::ustring::const_iterator it = text.begin(); it != text.end(); ++it) {
    const gunichar ch = *it;
    if (ch == 0x2026) {
      out.push_back('.');
      out.push_back('.');
      out.push_back('.');
      continue;
    }
    out.push_back(map_char(ch));
  }
  return out;
}

int text_px(int glyphs, int scale, int pitch) {
  if (glyphs <= 0) return 0;
  return glyphs * kAdvance * scale * pitch - scale * pitch;
}

void fill_px(const Cairo::RefPtr<Cairo::Context>& cr, int x, int y, int n) {
  cr->rectangle(x, y, n, n);
  cr->fill();
}

void draw_code(const Cairo::RefPtr<Cairo::Context>& cr, unsigned code, int x, int y, int scale,
               int pitch) {
  std::uint8_t rows[7];
  const bool known = lcd_glyph(code, rows);
  const int cell = scale * pitch;
  cr->set_source_rgb(kInk.r, kInk.g, kInk.b);
  if (!known) {
    cr->rectangle(x, y, kCols * cell, kRows * cell);
    cr->set_line_width(std::max(1, cell / 2));
    cr->stroke();
    return;
  }
  for (int row = 0; row < kRows; ++row) {
    for (int col = 0; col < kCols; ++col) {
      if ((rows[row] & (1 << (4 - col))) == 0) continue;
      fill_px(cr, x + col * cell, y + row * cell, cell);
    }
  }
}

void draw_block(const Cairo::RefPtr<Cairo::Context>& cr, int x, int y, int scale, int pitch) {
  const int cell = scale * pitch;
  cr->set_source_rgb(kInk.r, kInk.g, kInk.b);
  cr->rectangle(x, y, kCols * cell, kRows * cell);
  cr->fill();
}

Glib::ustring fit_result(const Glib::ustring& text, int scale, int min_scale, int pitch, int width,
                          int& used_scale) {
  used_scale = scale;
  if (min_scale < 1) min_scale = 1;
  if (used_scale < min_scale) used_scale = min_scale;
  const int limit = std::max(kAdvance * pitch, width - pitch * 4);
  while (used_scale > min_scale && text_px(static_cast<int>(codes_of(text).size()), used_scale, pitch) > limit) {
    --used_scale;
  }
  std::vector<unsigned> codes = codes_of(text);
  if (text_px(static_cast<int>(codes.size()), used_scale, pitch) <= limit) {
    return text;
  }
  const int budget = std::max(kAdvance * pitch, width - pitch * 4);
  Glib::ustring out = text;
  while (out.size() > 1 &&
         text_px(static_cast<int>(codes_of(out + "..").size()), used_scale, pitch) > budget) {
    out.erase(out.size() - 1, 1);
  }
  return out + "..";
}

}  // namespace

LcdView::LcdView() {
  set_size_request(-1, 108);
  set_hexpand(true);
  set_can_focus(false);
  active_us_ = g_get_monotonic_time();
  blink_ = Glib::signal_timeout().connect(sigc::mem_fun(*this, &LcdView::on_blink), 480);
}

LcdView::~LcdView() {
  blink_.disconnect();
}

void LcdView::set_compact(bool on) {
  if (compact_ == on) return;
  compact_ = on;
  set_vexpand(!on);
  set_size_request(-1, on ? 64 : 120);
  queue_draw();
}

void LcdView::note_activity(const Glib::ustring& entry, int cursor) {
  if (entry == entry_ && cursor == cursor_) return;
  active_us_ = g_get_monotonic_time();
  idle_ = false;
  blink_on_ = true;
  if (!blink_.connected()) {
    blink_ = Glib::signal_timeout().connect(sigc::mem_fun(*this, &LcdView::on_blink), 480);
  }
}

void LcdView::describe() {
  if (!get_accessible()) return;
  Glib::ustring desc = entry_.empty() ? Glib::ustring("0") : entry_;
  if (error_ && !result_.empty()) {
    desc += " error " + result_;
  } else if (!result_.empty()) {
    desc += " equals " + result_;
  }
  if (!angle_.empty()) desc += " " + angle_;
  if (!base_.empty()) desc += " " + base_;
  if (!width_.empty()) desc += " " + width_ + " bit";
  get_accessible()->set_name("Calculator display");
  get_accessible()->set_description(desc);
}

void LcdView::set_focused(bool on) {
  if (focused_ == on) return;
  focused_ = on;
  blink_on_ = true;
  queue_draw();
}

void LcdView::set_cursor(int cursor) {
  if (cursor < 0) cursor = 0;
  if (cursor > static_cast<int>(entry_.size())) cursor = static_cast<int>(entry_.size());
  if (cursor == cursor_) return;
  cursor_ = cursor;
  note_activity(entry_, cursor_ + 1);
  cursor_ = cursor;
  queue_draw();
}

void LcdView::show_state(const Glib::ustring& entry, int cursor, const Glib::ustring& result, bool error,
                         const Glib::ustring& angle, const Glib::ustring& base, const Glib::ustring& width,
                         bool focused, bool settled) {
  note_activity(entry, cursor);
  entry_ = entry;
  cursor_ = std::max(0, cursor);
  if (cursor_ > static_cast<int>(entry_.size())) cursor_ = static_cast<int>(entry_.size());
  result_ = result;
  error_ = error;
  settled_ = settled;
  angle_ = angle;
  base_ = base;
  width_ = width;
  focused_ = focused;
  describe();
  queue_draw();
}

bool LcdView::on_blink() {
  const std::int64_t age = g_get_monotonic_time() - active_us_;
  if (age > 7000000) idle_ = true;
  if (focused_ && !idle_) blink_on_ = !blink_on_;
  else blink_on_ = true;
  queue_draw();
  return true;
}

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

bool LcdView::on_draw(const Cairo::RefPtr<Cairo::Context>& cr) {
  const int w = std::max(1, get_allocated_width());
  const int h = std::max(1, get_allocated_height());
  get_style_context()->render_background(cr, 0, 0, w, h);

  constexpr double kRadius = 6;
  round_rect(cr, 0.5, 0.5, w - 1, h - 1, kRadius);
  cr->set_source_rgb(0x3A / 255.0, 0x44 / 255.0, 0x50 / 255.0);
  cr->fill();

  const double inset = 2.5;
  const int x0 = static_cast<int>(inset + 1);
  const int y0 = static_cast<int>(inset + 1);
  const int gw = std::max(1, w - x0 * 2);
  const int gh = std::max(1, h - y0 * 2);
  round_rect(cr, x0, y0, gw, gh, kRadius - 2);
  cr->set_source_rgb(kGlass.r, kGlass.g, kGlass.b);
  cr->fill_preserve();
  cr->clip();

  cr->set_source_rgba(kShade.r, kShade.g, kShade.b, 0.85);
  cr->rectangle(x0, y0, gw, 2);
  cr->rectangle(x0, y0, 2, gh);
  cr->fill();
  cr->set_source_rgba(0xE4 / 255.0, 0xEB / 255.0, 0xD4 / 255.0, 0.55);
  cr->rectangle(x0, y0 + gh - 2, gw, 2);
  cr->rectangle(x0 + gw - 2, y0, 2, gh);
  cr->fill();

  const int pitch = compact_ ? 1 : 2;
  cr->set_source_rgb(kGrid.r, kGrid.g, kGrid.b);
  for (int y = y0; y < y0 + gh; y += pitch) {
    for (int x = x0; x < x0 + gw; x += pitch) {
      cr->rectangle(x, y, 1, 1);
    }
  }
  cr->fill();

  const int pad = pitch * 2;
  const int inner_l = x0 + pad;
  const int inner_r = x0 + gw - pad;
  const int inner_w = std::max(kAdvance * pitch, inner_r - inner_l);

  auto paint = [&](const Glib::ustring& text, int scale, int y, bool right, bool with_cursor, int cursor_at) {
    int used = scale;
    Glib::ustring shown = text;
    if (!with_cursor) shown = fit_result(text, scale, scale, pitch, inner_w, used);
    const int step = kAdvance * used * pitch;
    const std::vector<unsigned> codes = codes_of(shown);
    const int glyphs = static_cast<int>(codes.size()) + (with_cursor ? 1 : 0);
    const int ink = text_px(std::max(1, glyphs), used, pitch);
    int origin = right ? inner_r - ink - pitch : inner_l;
    if (origin < inner_l) origin = inner_l;
    int scroll = 0;
    if (with_cursor) {
      const int cursor_x = std::max(0, cursor_at) * step;
      const int limit = std::max(0, inner_w - step);
      if (cursor_x > limit) scroll = cursor_x - limit;
    }
    cr->save();
    cr->rectangle(inner_l, y, inner_w, kRows * used * pitch);
    cr->clip();
    int pen = origin - scroll;
    const int last = static_cast<int>(codes.size());
    for (int i = 0; i <= last; ++i) {
      if (with_cursor && i == cursor_at) {
        if (blink_on_ || !focused_ || idle_) draw_block(cr, pen, y, used, pitch);
        pen += step;
      }
      if (i < last) {
        draw_code(cr, codes[static_cast<std::size_t>(i)], pen, y, used, pitch);
        pen += step;
      }
    }
    cr->restore();
    return used;
  };

  Glib::ustring ann = angle_.empty() ? Glib::ustring("DEG") : angle_;
  if (!base_.empty()) ann += "  " + base_;
  if (!width_.empty()) ann += "  " + width_;
  const int ann_h = kRows * pitch;
  paint(ann, 1, y0 + pad, false, false, -1);

  int big_scale = compact_ ? 2 : 3;
  const int floor = y0 + pad + ann_h + pitch * 2;
  if (settled_) {
    while (big_scale > 1) {
      const int small_h = kRows * std::max(1, big_scale - 1) * pitch;
      const int need = small_h + pitch * 2 + kRows * big_scale * pitch;
      if (y0 + gh - pad - need >= floor) break;
      --big_scale;
    }
  }
  const int big_h = kRows * big_scale * pitch;
  const int y_big = y0 + gh - pad - big_h;
  if (settled_) {
    int used_big = big_scale;
    const int min_big = std::max(1, big_scale - 1);
    const Glib::ustring big = fit_result(result_, big_scale, min_big, pitch, inner_w, used_big);
    const int y_fit = y0 + gh - pad - kRows * used_big * pitch;
    const int small_scale = std::max(1, used_big - 1);
    int used_small = small_scale;
    const Glib::ustring small = fit_result(entry_, small_scale, small_scale, pitch, inner_w, used_small);
    const int y_small = y_fit - pitch * 2 - kRows * used_small * pitch;
    paint(small, used_small, y_small, true, false, -1);
    paint(big, used_big, y_fit, true, false, -1);
  } else {
    const bool blank = entry_.empty();
    const Glib::ustring big = blank ? Glib::ustring("0") : entry_;
    const int cursor_at = blank ? 1 : cursor_;
    paint(big, big_scale, y_big, true, true, cursor_at);
  }
  return true;
}

}  // namespace lc

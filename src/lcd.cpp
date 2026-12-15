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

Glib::ustring fit_result(const Glib::ustring& text, int scale, int pitch, int width, int& used_scale) {
  used_scale = scale;
  const int limit = std::max(kAdvance * pitch, width - pitch * 4);
  while (used_scale > 1 && text_px(static_cast<int>(codes_of(text).size()), used_scale, pitch) > limit) {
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

Rgb mix(const Gdk::RGBA& color, double toward_black) {
  const double k = 1.0 - toward_black;
  return Rgb{color.get_red() * k, color.get_green() * k, color.get_blue() * k};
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
  set_size_request(-1, on ? 58 : 108);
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
                         bool focused) {
  note_activity(entry, cursor);
  entry_ = entry;
  cursor_ = std::max(0, cursor);
  if (cursor_ > static_cast<int>(entry_.size())) cursor_ = static_cast<int>(entry_.size());
  result_ = result;
  error_ = error;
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

bool LcdView::on_draw(const Cairo::RefPtr<Cairo::Context>& cr) {
  const int w = std::max(1, get_allocated_width());
  const int h = std::max(1, get_allocated_height());
  get_style_context()->render_background(cr, 0, 0, w, h);

  const Gdk::RGBA theme = get_style_context()->get_background_color(get_style_context()->get_state());
  const Rgb hi = mix(theme, -0.18);
  const Rgb lo = mix(theme, 0.28);
  cr->set_source_rgb(lo.r, lo.g, lo.b);
  cr->rectangle(0, 0, w, kBezel);
  cr->rectangle(0, 0, kBezel, h);
  cr->fill();
  cr->set_source_rgb(std::min(1.0, hi.r), std::min(1.0, hi.g), std::min(1.0, hi.b));
  cr->rectangle(0, h - kBezel, w, kBezel);
  cr->rectangle(w - kBezel, 0, kBezel, h);
  cr->fill();

  const int x0 = kBezel;
  const int y0 = kBezel;
  const int gw = std::max(1, w - kBezel * 2);
  const int gh = std::max(1, h - kBezel * 2);
  cr->set_source_rgb(kGlass.r, kGlass.g, kGlass.b);
  cr->rectangle(x0, y0, gw, gh);
  cr->fill();
  cr->set_source_rgb(kShade.r, kShade.g, kShade.b);
  cr->rectangle(x0, y0, gw, 2);
  cr->rectangle(x0, y0, 2, gh);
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
  int y = y0 + pad;

  auto line = [&](const Glib::ustring& text, int scale, bool right, bool with_cursor) {
    int used = scale;
    Glib::ustring shown = text;
    if (!with_cursor) {
      shown = fit_result(text, scale, pitch, inner_w, used);
    } else {
      used = scale;
    }
    const int step = kAdvance * used * pitch;
    const int glyphs = static_cast<int>(codes_of(shown).size()) + (with_cursor ? 1 : 0);
    const int ink = text_px(std::max(1, glyphs), used, pitch);
    int origin = right ? inner_r - ink - pitch : inner_l;
    if (origin < inner_l) origin = inner_l;

    cr->save();
    cr->rectangle(inner_l, y, inner_w, kRows * used * pitch);
    cr->clip();

    int scroll = 0;
    if (with_cursor) {
      const int cursor_x = cursor_ * step;
      const int limit = inner_w - step;
      if (cursor_x - scroll > limit) scroll = cursor_x - std::max(0, limit);
      if (cursor_x < scroll) scroll = cursor_x;
    }
    const std::vector<unsigned> codes = codes_of(shown);
    int pen = origin - scroll;
    for (int i = 0; i <= static_cast<int>(codes.size()); ++i) {
      if (with_cursor && i == cursor_) {
        if (blink_on_ || !focused_ || idle_) draw_block(cr, pen, y, used, pitch);
        pen += step;
      }
      if (i < static_cast<int>(codes.size())) {
        draw_code(cr, codes[static_cast<std::size_t>(i)], pen, y, used, pitch);
        pen += step;
      }
    }
    cr->restore();
    y += kRows * used * pitch + pitch * 2;
    (void)glyphs;
  };

  Glib::ustring ann = angle_.empty() ? Glib::ustring("DEG") : angle_;
  if (!base_.empty()) ann += "  " + base_;
  if (!width_.empty()) ann += "  " + width_;
  line(ann, 1, false, false);

  int result_scale = compact_ ? 2 : 3;
  int entry_scale = std::max(1, result_scale - 1);
  const int budget = gh - pad * 2;
  while (result_scale > 1) {
    entry_scale = std::max(1, result_scale - 1);
    const int need = kRows * pitch + pitch * 2 + kRows * result_scale * pitch + pitch * 2 +
                     kRows * entry_scale * pitch;
    if (need <= budget) break;
    --result_scale;
  }
  entry_scale = std::max(1, result_scale - 1);
  const Glib::ustring shown_result = result_.empty() && entry_.empty() && !error_ ? Glib::ustring("0") : result_;
  line(shown_result, result_scale, true, false);
  line(entry_, entry_scale, false, true);
  return true;
}

}  // namespace lc

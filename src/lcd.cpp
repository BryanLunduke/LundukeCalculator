// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 LCOS <lcos@lunduke.com>

#include "lcd.hpp"

#include "lcdfont.hpp"
#include "text.hpp"
#include "theme.hpp"

#include <gdkmm/rgba.h>
#include <glibmm/main.h>

#include <glib.h>

#include <algorithm>
#include <cstdint>
#include <string>
#include <vector>

namespace lc {

namespace {

constexpr int kCols = kLcdCols;
constexpr int kRows = kLcdRows;
static_assert(kCols == 5, "LCD glyphs are 5 columns");
static_assert(kRows == 7, "LCD glyphs are 7 rows");


unsigned map_char(gunichar ch) {
  if (ch == 0x2212 || ch == 0x2013 || ch == 0x2014) return 0x2212;
  if (ch == 0x00D7) return 0x00D7;
  if (ch == 0x00F7) return 0x00F7;
  if (ch == 0x00B0) return 0x00B0;
  if (ch == 0x2026) return 0x2026;
  if (ch == 0x03C0) return 0x03C0;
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
    out.push_back(map_char(*it));
  }
  return out;
}

void fill_px(const Cairo::RefPtr<Cairo::Context>& cr, int x, int y, int n) {
  cr->rectangle(x, y, n, n);
  cr->fill();
}

void draw_code(const Cairo::RefPtr<Cairo::Context>& cr, unsigned code, int x, int y, int scale,
               int pitch, bool settling) {
  std::uint8_t rows[7];
  const bool known = lcd_glyph(code, rows);
  const int cell = scale * pitch;
  const Rgb ink = palette().ink;
  const Rgb shadow = palette().ink_shadow;
  if (!known) {
    cr->set_source_rgb(ink.r, ink.g, ink.b);
    cr->rectangle(x, y, kCols * cell, kRows * cell);
    cr->set_line_width(std::max(1, cell / 2));
    cr->stroke();
    return;
  }
  cr->set_source_rgba(shadow.r, shadow.g, shadow.b, settling ? 0.18 : 0.32);
  for (int row = 0; row < kRows; ++row) {
    for (int col = 0; col < kCols; ++col) {
      if ((rows[row] & (1 << (4 - col))) == 0) continue;
      fill_px(cr, x + col * cell + 1, y + row * cell + 1, cell);
    }
  }
  cr->set_source_rgba(ink.r, ink.g, ink.b, settling ? 0.82 : 1.0);
  for (int row = 0; row < kRows; ++row) {
    for (int col = 0; col < kCols; ++col) {
      if ((rows[row] & (1 << (4 - col))) == 0) continue;
      fill_px(cr, x + col * cell, y + row * cell, cell);
    }
  }
}

// Selection keeps the normal ink glyphs. A band mixed toward the ink, plus an
// underline, marks the range without punching holes in the 5x7 strokes.
Rgb selection_band() {
  const Rgb glass = palette().glass;
  const Rgb ink = palette().ink;
  constexpr double kInk = 0.38;
  return Rgb{glass.r + (ink.r - glass.r) * kInk, glass.g + (ink.g - glass.g) * kInk,
             glass.b + (ink.b - glass.b) * kInk};
}

}  // namespace

LcdView::LcdView() {
  // Silk strip, annunciator, expression, and result. Fixed in every mode.
  set_size_request(-1, 122);
  set_hexpand(true);
  set_vexpand(false);
  set_can_focus(false);
  active_us_ = g_get_monotonic_time();
}

LcdView::~LcdView() {
  blink_.disconnect();
  settle_.disconnect();
}

void LcdView::begin_settle() {
  const std::int64_t now = g_get_monotonic_time();
  const bool rapid = last_change_us_ != 0 && (now - last_change_us_) < 45000;
  last_change_us_ = now;
  if (settle_.connected()) settle_.disconnect();
  if (rapid || g_getenv("LUNDUKE_CALC_NOBLINK")) {
    settling_ = false;
    return;
  }
  settling_ = true;
  settle_ = Glib::signal_timeout().connect(
      [this] {
        settling_ = false;
        queue_draw();
        return false;
      },
      45);
}

void LcdView::set_flags(bool memory, bool busy, bool tape) {
  if (memory_ == memory && busy_ == busy && tape_ == tape) return;
  memory_ = memory;
  busy_ = busy;
  tape_ = tape;
  queue_draw();
}

void LcdView::set_rpn(bool on) {
  rpn_ = on;
  if (!on) {
    rpn_base_.clear();
    rpn_width_.clear();
  }
  const int glass = !on ? 122 : (rpn_base_.empty() ? 172 : 154);
  set_size_request(-1, glass);
  queue_resize();
  queue_draw();
}

void LcdView::set_rpn_flags(bool lastx, const Glib::ustring& format, int depth) {
  lastx_ = lastx;
  rpn_format_ = format;
  rpn_depth_ = depth;
  queue_draw();
}

void LcdView::set_rpn_prog(const Glib::ustring& base, const Glib::ustring& width) {
  rpn_base_ = base;
  rpn_width_ = width;
  if (rpn_) set_size_request(-1, rpn_base_.empty() ? 172 : 154);
  queue_resize();
  queue_draw();
}

void LcdView::show_rpn(const std::string& t, const std::string& z, const std::string& y, const std::string& x,
                       bool classic, bool error, const Glib::ustring& angle, bool focused) {
  rpn_t_ = Glib::ustring(sanitize_utf8(t));
  rpn_z_ = Glib::ustring(sanitize_utf8(z));
  rpn_y_ = Glib::ustring(sanitize_utf8(y));
  rpn_x_ = Glib::ustring(sanitize_utf8(x));
  rpn_t_codes_ = codes_of(rpn_t_);
  rpn_z_codes_ = codes_of(rpn_z_);
  rpn_y_codes_ = codes_of(rpn_y_);
  rpn_x_codes_ = codes_of(rpn_x_);
  rpn_classic_ = classic;
  rpn_error_ = error;
  angle_ = angle;
  focused_ = focused;
  settled_ = !focused;
  result_ = rpn_x_;
  entry_ = rpn_x_;
  describe();
  queue_draw();
}

void LcdView::set_digits(int digits) {
  if (digits < 1) digits = 1;
  if (digits_ == digits) return;
  digits_ = digits;
  queue_draw();
}

void LcdView::restyle() { queue_draw(); }

void LcdView::cache_codes() {
  entry_codes_ = codes_of(entry_);
  result_codes_ = codes_of(result_);
}

void LcdView::ensure_blink() {
  if (g_getenv("LUNDUKE_CALC_NOBLINK")) {
    blink_on_ = true;
    if (blink_.connected()) blink_.disconnect();
    return;
  }
  const bool want = focused_ && !settled_ && !idle_;
  if (want) {
    if (!blink_.connected()) {
      blink_ = Glib::signal_timeout().connect(sigc::mem_fun(*this, &LcdView::on_blink), 480);
    }
  } else if (blink_.connected()) {
    blink_.disconnect();
  }
}

void LcdView::note_activity(const Glib::ustring& entry, int cursor) {
  if (entry == entry_ && cursor == cursor_) return;
  active_us_ = g_get_monotonic_time();
  idle_ = false;
  blink_on_ = true;
  ensure_blink();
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
  if (on) {
    idle_ = false;
    active_us_ = g_get_monotonic_time();
  }
  ensure_blink();
  queue_draw();
}

void LcdView::set_cursor(int cursor) {
  if (cursor < 0) cursor = 0;
  const int limit = static_cast<int>(entry_codes_.size());
  if (cursor > limit) cursor = limit;
  if (cursor == cursor_) return;
  note_activity(entry_, cursor);
  cursor_ = cursor;
  queue_draw();
}

void LcdView::set_selection(int lo, int hi) {
  if (lo > hi) std::swap(lo, hi);
  if (lo < 0) lo = 0;
  if (hi < 0) hi = 0;
  if (lo == sel_lo_ && hi == sel_hi_) return;
  sel_lo_ = lo;
  sel_hi_ = hi;
  queue_draw();
}

void LcdView::show_state(const std::string& entry, int cursor, const std::string& result, bool error,
                         const Glib::ustring& angle, const Glib::ustring& base, const Glib::ustring& width,
                         bool focused, bool settled, int sel_lo, int sel_hi) {
  const Glib::ustring safe_entry = Glib::ustring(sanitize_utf8(entry));
  const Glib::ustring safe_result = Glib::ustring(sanitize_utf8(result));
  const bool entry_changed = safe_entry != entry_;
  const bool result_changed = safe_result != result_;
  note_activity(safe_entry, cursor);
  entry_ = safe_entry;
  result_ = safe_result;
  if (entry_changed || result_changed) {
    cache_codes();
    begin_settle();
  }
  cursor_ = std::max(0, cursor);
  if (cursor_ > static_cast<int>(entry_codes_.size())) cursor_ = static_cast<int>(entry_codes_.size());
  if (sel_lo > sel_hi) std::swap(sel_lo, sel_hi);
  sel_lo_ = std::max(0, sel_lo);
  sel_hi_ = std::max(0, sel_hi);
  error_ = error;
  settled_ = settled;
  angle_ = angle;
  base_ = base;
  width_ = width;
  focused_ = focused;
  if (!focused_ || settled_) blink_on_ = true;
  ensure_blink();
  describe();
  queue_draw();
}

bool LcdView::on_blink() {
  if (!focused_ || settled_) {
    blink_on_ = true;
    return false;
  }
  const std::int64_t age = g_get_monotonic_time() - active_us_;
  if (age > 7000000) {
    idle_ = true;
    blink_on_ = true;
    if (have_cursor_) queue_draw_area(cursor_x_, cursor_y_, cursor_w_, cursor_h_);
    else queue_draw();
    return false;
  }
  blink_on_ = !blink_on_;
  if (have_cursor_) queue_draw_area(cursor_x_, cursor_y_, cursor_w_, cursor_h_);
  else queue_draw();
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
  double clip_x1 = 0;
  double clip_y1 = 0;
  double clip_x2 = w;
  double clip_y2 = h;
  cr->get_clip_extents(clip_x1, clip_y1, clip_x2, clip_y2);

  const Palette& pal = palette();
  paint_chassis(cr, w, h);

  // Keep the glass the same height on every faceplate. Braun Light simply
  // leaves the header blank instead of growing the LCD into that strip.
  const int silk_h = 18;
  if (pal.show_silk) {
    auto layout = create_pango_layout("LUNDUKE CALCULATOR");
    Pango::FontDescription silk_font("DejaVu Sans");
    silk_font.set_size(7 * PANGO_SCALE);
    silk_font.set_weight(Pango::WEIGHT_BOLD);
    layout->set_font_description(silk_font);
    cr->set_source_rgb(pal.silk.r, pal.silk.g, pal.silk.b);
    cr->move_to(8, 3);
    layout->show_in_cairo_context(cr);
    if (pal.solar_cells > 0) {
      const int cell_w = 14;
      const int gap = 3;
      const int total = pal.solar_cells * cell_w + (pal.solar_cells - 1) * gap;
      int sx = w - 10 - total;
      const int sy = 4;
      for (int i = 0; i < pal.solar_cells; ++i) {
        cr->set_source_rgb(pal.solar.r, pal.solar.g, pal.solar.b);
        cr->rectangle(sx, sy, cell_w, 9);
        cr->fill();
        cr->set_source_rgba(pal.solar_hi.r, pal.solar_hi.g, pal.solar_hi.b, 0.85);
        cr->rectangle(sx, sy, cell_w, 2);
        cr->fill();
        cr->set_source_rgba(0, 0, 0, 0.35);
        cr->rectangle(sx, sy + 7, cell_w, 2);
        cr->fill();
        sx += cell_w + gap;
      }
    }
  }

  constexpr double kRadius = 5;
  round_rect(cr, 0.5, silk_h + 0.5, w - 1, h - silk_h - 1, kRadius);
  cr->set_source_rgb(pal.lcd_bezel.r, pal.lcd_bezel.g, pal.lcd_bezel.b);
  cr->fill();

  const double inset = 2.5;
  const int x0 = static_cast<int>(inset + 1);
  const int y0 = silk_h + static_cast<int>(inset + 1);
  const int gw = std::max(1, w - x0 * 2);
  const int gh = std::max(1, h - y0 - static_cast<int>(inset + 1));
  round_rect(cr, x0, y0, gw, gh, kRadius - 2);
  const Rgb glass = pal.glass;
  cr->set_source_rgb(glass.r, glass.g, glass.b);
  cr->fill_preserve();
  cr->clip();

  cr->set_source_rgba(pal.glass_shade.r, pal.glass_shade.g, pal.glass_shade.b, 0.85);
  cr->rectangle(x0, y0, gw, 2);
  cr->rectangle(x0, y0, 2, gh);
  cr->fill();
  cr->set_source_rgba(pal.glass_lip.r, pal.glass_lip.g, pal.glass_lip.b, 0.55);
  cr->rectangle(x0, y0 + gh - 2, gw, 2);
  cr->rectangle(x0 + gw - 2, y0, 2, gh);
  cr->fill();

  constexpr int pitch = 2;
  // Pixel font. Antialiasing would blur a 1-dot grid and the integer scale.
  cr->set_antialias(Cairo::ANTIALIAS_NONE);
  const Rgb ghost = pal.ghost;
  cr->set_source_rgb(ghost.r, ghost.g, ghost.b);
  const int grid_x0 = std::max(x0, static_cast<int>(clip_x1) - 1);
  const int grid_x1 = std::min(x0 + gw, static_cast<int>(clip_x2) + 1);
  const int grid_y0 = std::max(y0, static_cast<int>(clip_y1) - 1);
  const int grid_y1 = std::min(y0 + gh, static_cast<int>(clip_y2) + 1);
  for (int y = y0; y < y0 + gh; y += pitch) {
    if (y < grid_y0 || y > grid_y1) continue;
    for (int x = x0; x < x0 + gw; x += pitch) {
      if (x < grid_x0 || x > grid_x1) continue;
      cr->rectangle(x, y, 1, 1);
    }
  }
  cr->fill();

  const int pad = pitch * 2;
  const int inner_l = x0 + pad;
  const int inner_r = x0 + gw - pad;
  const int inner_w = std::max(kLcdAdvance * pitch, inner_r - inner_l);
  have_cursor_ = false;

  if (rpn_) {
    const int ann_h = kRows * pitch;
    const int ann_y = y0 + pad;
    auto lamp = [&](const Glib::ustring& text, bool on, int& x) {
      const std::vector<unsigned> codes = codes_of(text);
      const Rgb ink = palette().ink;
      if (on) cr->set_source_rgb(ink.r, ink.g, ink.b);
      else cr->set_source_rgba(ink.r, ink.g, ink.b, 0.22);
      int pen = x;
      const int cell = pitch;
      for (unsigned code : codes) {
        std::uint8_t rows[7];
        if (lcd_glyph(code, rows)) {
          for (int row = 0; row < kRows; ++row) {
            for (int col = 0; col < kCols; ++col) {
              if ((rows[row] & (1 << (4 - col))) == 0) continue;
              fill_px(cr, pen + col * cell, ann_y + row * cell, cell);
            }
          }
        }
        pen += kLcdAdvance * cell;
      }
      x = pen + pitch * 2;
    };
    int lamp_x = inner_l;
    lamp("RPN", true, lamp_x);
    if (!rpn_base_.empty()) {
      lamp(rpn_base_, true, lamp_x);
      if (!rpn_width_.empty()) lamp(rpn_width_, true, lamp_x);
    } else {
      lamp("DEG", angle_ == "DEG", lamp_x);
      lamp("RAD", angle_ == "RAD", lamp_x);
    }
    if (!rpn_format_.empty()) lamp(rpn_format_, true, lamp_x);
    if (rpn_depth_ > 4) lamp(std::to_string(rpn_depth_), true, lamp_x);
    int right_x = inner_r;
    auto lamp_right = [&](const Glib::ustring& text, bool on) {
      const int width_px = static_cast<int>(text.size()) * kLcdAdvance * pitch;
      right_x -= width_px;
      int x = right_x;
      lamp(text, on, x);
      right_x -= pitch * 2;
    };
    lamp_right("TAPE", tape_);
    lamp_right("BUSY", busy_);
    lamp_right("MEM", memory_);
    lamp_right("LASTx", lastx_);

    auto paint_tag = [&](const char* tag, int y) {
      const std::vector<unsigned> tag_codes = codes_of(tag);
      int pen = inner_l;
      const int cell = pitch;
      cr->set_source_rgba(palette().ink.r, palette().ink.g, palette().ink.b, 0.75);
      for (unsigned code : tag_codes) {
        std::uint8_t rows[7];
        if (lcd_glyph(code, rows)) {
          for (int row = 0; row < kRows; ++row) {
            for (int col = 0; col < kCols; ++col) {
              if ((rows[row] & (1 << (4 - col))) == 0) continue;
              fill_px(cr, pen + col * cell, y + row * cell, cell);
            }
          }
        }
        pen += kLcdAdvance * cell;
      }
      return pen + pitch * 2;
    };
    auto paint_value = [&](const Glib::ustring& text, const std::vector<unsigned>& codes_in, int scale, int y,
                           int left) {
      std::vector<unsigned> codes = codes_in;
      const int budget = std::max(8, inner_r - left);
      const int glyph_budget = std::max(4, budget / std::max(1, kLcdAdvance * pitch));
      if (lcd_is_wide_integer(text.raw()) && static_cast<int>(codes.size()) > glyph_budget) {
        codes = codes_of(lcd_scientific_integer(text.raw(), digits_));
      }
      LcdFit fit = fit_lcd_glyphs(codes, scale, 1, pitch, budget);
      const int used = fit.scale;
      const int step = kLcdAdvance * used * pitch;
      LcdAlign align = lcd_place(fit.codes, used, pitch, x0, left, inner_r, true, false, -1, pitch);
      int origin = align.origin;
      for (std::size_t i = 0; i < fit.codes.size(); ++i) {
        draw_code(cr, fit.codes[i], origin, y, used, pitch, settling_);
        origin += step;
      }
    };

    const char* tags[4] = {rpn_classic_ ? "T:" : "4:", rpn_classic_ ? "Z:" : "3:", rpn_classic_ ? "Y:" : "2:",
                           rpn_classic_ ? "X:" : "1:"};
    const Glib::ustring* texts[4] = {&rpn_t_, &rpn_z_, &rpn_y_, &rpn_x_};
    const std::vector<unsigned>* lines[4] = {&rpn_t_codes_, &rpn_z_codes_, &rpn_y_codes_, &rpn_x_codes_};
    int y = y0 + pad + ann_h + pitch * 3;
    for (int i = 0; i < 3; ++i) {
      const int left = paint_tag(tags[i], y);
      paint_value(*texts[i], *lines[i], 1, y, left);
      y += kRows * pitch + pitch * 3;
    }
    int x_scale = 2;
    const int x_h = kRows * x_scale * pitch;
    int y_x = y0 + gh - pad - x_h;
    if (y_x < y) y_x = y;
    const int x_left = paint_tag(tags[3], y_x + (x_h - kRows * pitch) / 2);
    paint_value(*texts[3], *lines[3], x_scale, y_x, x_left);
    (void)rpn_error_;
    return true;
  }

  auto paint = [&](const std::vector<unsigned>& codes_in, int scale, int min_scale, int y, bool right,
                   bool with_cursor, int cursor_at) {
    // The entry scrolls with the cursor. Results shrink, then ellipsize once.
    LcdFit fit = with_cursor ? LcdFit{codes_in, scale}
                             : fit_lcd_glyphs(codes_in, scale, min_scale, pitch, inner_w);
    if (with_cursor) {
      while (fit.scale > min_scale) {
        const int ink = lcd_ink_px(lcd_ink_cols(fit.codes, false, -1), fit.scale, pitch);
        if (ink <= inner_w) break;
        --fit.scale;
      }
    }
    const int used = fit.scale;
    const int step = kLcdAdvance * used * pitch;
    std::vector<unsigned> codes = fit.codes;
    bool lead_ellipsis = false;
    int text_clip_l = inner_l;
    // Last lit column, not the glyph cell. A "1" or a "." leaves the right
    // column dark; counting that column (or a trailing space) as ink pushed
    // the number left of the margin. The margin itself is one grid dot,
    // snapped, so scale 1 and scale 3 share an edge and an odd window width
    // cannot add a partial column. The caret is a thin mark and does not
    // reserve a block cell, so the entry stays right-aligned to its last dot.
    LcdAlign align = lcd_place(codes, used, pitch, x0, inner_l, inner_r, right, false, -1, pitch);
    int origin = align.origin;
    int scroll = 0;
    int last = static_cast<int>(codes.size());
    const bool mid_caret = with_cursor && cursor_at >= 0 && cursor_at < last;
    if (with_cursor) {
      const int at = std::max(0, cursor_at);
      const int caret_px = at * kLcdAdvance * used * pitch;
      const bool caret_at_end = at >= last;
      const int ink = lcd_ink_px(lcd_ink_cols(codes, false, -1), used, pitch);
      if (ink > inner_w) {
        // Overflowing entry: keep the caret on the glass. A caret left at
        // the end shows the tail. The leading marker sits in its own cell,
        // and the glyphs are clipped so they cannot paint under it.
        if (caret_at_end) {
          lead_ellipsis = true;
          origin = align.right - ink;
          scroll = 0;
        } else {
          scroll = lcd_scroll(origin, caret_px, align.right);
          lead_ellipsis = origin - scroll < inner_l;
        }
        if (lead_ellipsis) text_clip_l = lcd_marker_text_left(inner_l, used, pitch);
      } else {
        scroll = lcd_entry_scroll(origin, caret_px, align.right, caret_at_end);
      }
    }
    const int cell = used * pitch;
    const int glyph_h = kRows * cell;
    if (lead_ellipsis) {
      cr->save();
      cr->rectangle(inner_l, y, text_clip_l - inner_l, glyph_h);
      cr->clip();
      draw_code(cr, 0x2026, inner_l, y, used, pitch, settling_);
      cr->restore();
    }
    const int bar = std::max(2, used);
    cr->save();
    // Leave room under the glyphs for the selection underline.
    cr->rectangle(text_clip_l, y, std::max(1, inner_r - text_clip_l), glyph_h + bar);
    cr->clip();
    int pen = origin - scroll;
    const int sel_lo = with_cursor ? sel_lo_ : 0;
    const int sel_hi = with_cursor ? sel_hi_ : 0;
    const bool have_sel = with_cursor && sel_hi > sel_lo;
    const Rgb band = selection_band();
    const Rgb ink = palette().ink;
    for (int i = 0; i < last; ++i) {
      if (have_sel && i >= sel_lo && i < sel_hi) {
        cr->set_source_rgb(band.r, band.g, band.b);
        cr->rectangle(pen, y, kLcdAdvance * cell, glyph_h);
        cr->fill();
        cr->set_source_rgb(ink.r, ink.g, ink.b);
        cr->rectangle(pen, y + glyph_h, kLcdAdvance * cell, bar);
        cr->fill();
      }
      if (mid_caret && i == cursor_at && (blink_on_ || !focused_ || idle_)) {
        cursor_x_ = pen;
        cursor_y_ = y;
        cursor_w_ = std::max(1, used);
        cursor_h_ = glyph_h;
        have_cursor_ = true;
        cr->set_source_rgba(ink.r, ink.g, ink.b, 0.72);
        cr->rectangle(pen, y, std::max(1, used), glyph_h);
        cr->fill();
      }
      const int gx = pen;
      const int gy = y;
      const int gw_px = kCols * cell;
      const int gh_px = glyph_h;
      if (gx + gw_px >= clip_x1 && gx <= clip_x2 && gy + gh_px >= clip_y1 && gy <= clip_y2) {
        draw_code(cr, codes[static_cast<std::size_t>(i)], pen, y, used, pitch, settling_);
      }
      pen += step;
    }
    cr->restore();
    return used;
  };

  const int ann_h = kRows * pitch;
  const int ann_y = y0 + pad;
  auto lamp = [&](const Glib::ustring& text, bool on, int& x) {
    const std::vector<unsigned> codes = codes_of(text);
    const Rgb ink = palette().ink;
    if (on) {
      cr->set_source_rgb(ink.r, ink.g, ink.b);
    } else {
      cr->set_source_rgba(ink.r, ink.g, ink.b, 0.22);
    }
    int pen = x;
    const int cell = pitch;
    for (unsigned code : codes) {
      std::uint8_t rows[7];
      if (lcd_glyph(code, rows)) {
        for (int row = 0; row < kRows; ++row) {
          for (int col = 0; col < kCols; ++col) {
            if ((rows[row] & (1 << (4 - col))) == 0) continue;
            fill_px(cr, pen + col * cell, ann_y + row * cell, cell);
          }
        }
      }
      pen += kLcdAdvance * cell;
    }
    x = pen + pitch * 2;
  };
  int lamp_x = inner_l;
  if (!base_.empty()) {
    lamp(base_, true, lamp_x);
    if (!width_.empty()) lamp(width_, true, lamp_x);
  } else {
    lamp("DEG", angle_ == "DEG", lamp_x);
    lamp("RAD", angle_ == "RAD", lamp_x);
  }
  int right_x = inner_r;
  auto lamp_right = [&](const Glib::ustring& text, bool on) {
    const int width_px = static_cast<int>(text.size()) * kLcdAdvance * pitch;
    right_x -= width_px;
    int x = right_x;
    lamp(text, on, x);
    right_x -= pitch * 2;
  };
  lamp_right("TAPE", tape_);
  lamp_right("BUSY", busy_);
  lamp_right("MEM", memory_);

  int big_scale = 3;
  const int floor = y0 + pad + ann_h + pitch * 2;
  const bool show_secondary = !result_codes_.empty();
  if (settled_ || show_secondary) {
    while (big_scale > 1) {
      const int small_h = kRows * std::max(1, big_scale - 1) * pitch;
      const int need = small_h + pitch * 2 + kRows * big_scale * pitch;
      if (y0 + gh - pad - need >= floor) break;
      --big_scale;
    }
  }
  const int glyph_budget = std::max(4, inner_w / std::max(1, kLcdAdvance * pitch));
  std::vector<unsigned> shown_codes = result_codes_;
  if (!error_ && lcd_is_wide_integer(result_) && static_cast<int>(result_codes_.size()) > glyph_budget) {
    shown_codes = codes_of(lcd_scientific_integer(result_, digits_));
  }
  std::vector<std::string> error_lines;
  if (error_ && !result_.empty()) {
    error_lines = lcd_error_lines(result_, glyph_budget);
  }

  auto paint_error_lines = [&](int bottom_y, int scale, int min_y) {
    const int line_h = kRows * scale * pitch;
    int y = bottom_y;
    for (int i = static_cast<int>(error_lines.size()) - 1; i >= 0; --i) {
      if (y >= min_y) {
        paint(codes_of(error_lines[static_cast<std::size_t>(i)]), scale, 1, y, true, false, -1);
      }
      y -= line_h + pitch * 2;
    }
    return y;
  };

  if (settled_) {
    // After equals the result is the large line and the expression sits above it.
    if (error_ && error_lines.size() > 1) {
      const int line_h = kRows * pitch;
      const int y_fit = y0 + gh - pad - line_h;
      const int above = paint_error_lines(y_fit, 1, floor);
      const int y_small = above - kRows * pitch;
      if (y_small >= floor) paint(entry_codes_, 1, 1, y_small, true, false, -1);
    } else {
      const LcdFit big = fit_lcd_glyphs(shown_codes, big_scale, 1, pitch, inner_w);
      const int y_fit = y0 + gh - pad - kRows * big.scale * pitch;
      const int small_scale = std::max(1, big.scale - 1);
      const int y_small = y_fit - pitch * 2 - kRows * small_scale * pitch;
      paint(entry_codes_, small_scale, 1, y_small, true, false, -1);
      paint(shown_codes, big.scale, 1, y_fit, true, false, -1);
    }
  } else {
    // While typing the entry is the large line. The preview, or an error such
    // as division by zero, is the smaller line above it.
    const bool blank = entry_codes_.empty();
    std::vector<unsigned> big_codes = blank ? std::vector<unsigned>{static_cast<unsigned>('0')} : entry_codes_;
    const int cursor_at = blank ? 1 : cursor_;
    // Height alone can leave a scale that is too wide for the glass. A
    // longer entry drops a scale instead of scrolling the leading digits
    // off the left edge.
    while (big_scale > 1) {
      const int ink = lcd_ink_px(lcd_ink_cols(big_codes, false, -1), big_scale, pitch);
      if (ink <= inner_w) break;
      --big_scale;
    }
    const int fit_h = kRows * big_scale * pitch;
    const int y_fit = y0 + gh - pad - fit_h;
    if (show_secondary) {
      const int small_scale = 1;
      if (error_ && error_lines.size() > 1) {
        const int y_small = y_fit - pitch * 2 - kRows * small_scale * pitch;
        // Keep both error lines under the DEG/RAD annunciators.
        int bottom = y_small;
        const int line_h = kRows * small_scale * pitch;
        const int top = bottom - (static_cast<int>(error_lines.size()) - 1) * (line_h + pitch * 2);
        if (top < floor) bottom += floor - top;
        if (bottom + line_h > y_fit) bottom = y_fit - line_h;
        paint_error_lines(bottom, small_scale, floor);
      } else {
        const int y_small = y_fit - pitch * 2 - kRows * small_scale * pitch;
        if (y_small >= floor) paint(shown_codes, small_scale, 1, y_small, true, false, -1);
      }
    }
    paint(big_codes, big_scale, 1, y_fit, true, true, cursor_at);
  }
  return true;
}

}  // namespace lc

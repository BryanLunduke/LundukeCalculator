// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 LCOS <lcos@lunduke.com>

#pragma once

#include <algorithm>
#include <cstdint>
#include <string>
#include <vector>

namespace lc {

// 5x7 pixel glyphs for U+0020 through U+007E. Bit 4 is the left column.
inline bool lcd_glyph(unsigned code, std::uint8_t rows[7]) {
  static const std::uint8_t kFont[95][7] = {
      {0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00},  // ' '
      {0x08, 0x08, 0x08, 0x08, 0x08, 0x00, 0x04},  // '!'
      {0x14, 0x14, 0x00, 0x00, 0x00, 0x00, 0x00},  // '"'
      {0x0A, 0x1F, 0x0A, 0x1F, 0x0A, 0x00, 0x00},  // '#'
      {0x0E, 0x14, 0x14, 0x0E, 0x0A, 0x0A, 0x1C},  // '$'
      {0x19, 0x19, 0x02, 0x04, 0x08, 0x13, 0x13},  // '%'
      {0x0C, 0x14, 0x08, 0x15, 0x0D, 0x0C, 0x00},  // '&'
      {0x08, 0x08, 0x00, 0x00, 0x00, 0x00, 0x00},  // "'"
      {0x04, 0x08, 0x08, 0x08, 0x08, 0x04, 0x00},  // '('
      {0x08, 0x04, 0x04, 0x04, 0x04, 0x08, 0x00},  // ')'
      {0x00, 0x11, 0x0A, 0x04, 0x0A, 0x11, 0x00},  // '*'
      {0x00, 0x04, 0x04, 0x1F, 0x04, 0x04, 0x00},  // '+'
      {0x00, 0x00, 0x00, 0x00, 0x04, 0x04, 0x08},  // ','
      {0x00, 0x00, 0x00, 0x1F, 0x00, 0x00, 0x00},  // '-'
      {0x00, 0x00, 0x00, 0x00, 0x00, 0x06, 0x06},  // '.'
      {0x01, 0x02, 0x02, 0x04, 0x08, 0x08, 0x10},  // '/'
      {0x0E, 0x11, 0x11, 0x11, 0x11, 0x11, 0x0E},  // '0'
      {0x04, 0x0C, 0x04, 0x04, 0x04, 0x04, 0x0E},  // '1'
      {0x0E, 0x11, 0x01, 0x02, 0x04, 0x08, 0x1F},  // '2'
      {0x0E, 0x11, 0x01, 0x0E, 0x01, 0x11, 0x0E},  // '3'
      {0x02, 0x06, 0x0A, 0x12, 0x1F, 0x02, 0x02},  // '4'
      {0x1F, 0x10, 0x1E, 0x01, 0x01, 0x11, 0x0E},  // '5'
      {0x0E, 0x10, 0x10, 0x1E, 0x11, 0x11, 0x0E},  // '6'
      {0x1F, 0x01, 0x02, 0x04, 0x04, 0x04, 0x04},  // '7'
      {0x0E, 0x11, 0x11, 0x0E, 0x11, 0x11, 0x0E},  // '8'
      {0x0E, 0x11, 0x11, 0x0F, 0x01, 0x11, 0x0E},  // '9'
      {0x00, 0x04, 0x04, 0x00, 0x04, 0x04, 0x00},  // ':'
      {0x00, 0x04, 0x04, 0x00, 0x04, 0x04, 0x08},  // ';'
      {0x02, 0x04, 0x08, 0x10, 0x08, 0x04, 0x02},  // '<'
      {0x00, 0x00, 0x1F, 0x00, 0x1F, 0x00, 0x00},  // '='
      {0x08, 0x04, 0x02, 0x01, 0x02, 0x04, 0x08},  // '>'
      {0x0E, 0x11, 0x02, 0x04, 0x04, 0x00, 0x04},  // '?'
      {0x0E, 0x11, 0x17, 0x15, 0x17, 0x10, 0x0E},  // '@'
      {0x0E, 0x11, 0x11, 0x1F, 0x11, 0x11, 0x11},  // 'A'
      {0x1E, 0x11, 0x11, 0x1E, 0x11, 0x11, 0x1E},  // 'B'
      {0x0E, 0x11, 0x10, 0x10, 0x10, 0x11, 0x0E},  // 'C'
      {0x1E, 0x11, 0x11, 0x11, 0x11, 0x11, 0x1E},  // 'D'
      {0x1F, 0x10, 0x10, 0x1E, 0x10, 0x10, 0x1F},  // 'E'
      {0x1F, 0x10, 0x10, 0x1E, 0x10, 0x10, 0x10},  // 'F'
      {0x0E, 0x11, 0x10, 0x17, 0x11, 0x11, 0x0E},  // 'G'
      {0x11, 0x11, 0x11, 0x1F, 0x11, 0x11, 0x11},  // 'H'
      {0x0E, 0x04, 0x04, 0x04, 0x04, 0x04, 0x0E},  // 'I'
      {0x07, 0x02, 0x02, 0x02, 0x02, 0x12, 0x1C},  // 'J'
      {0x11, 0x12, 0x14, 0x18, 0x14, 0x12, 0x11},  // 'K'
      {0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x1F},  // 'L'
      {0x11, 0x1B, 0x15, 0x15, 0x11, 0x11, 0x11},  // 'M'
      {0x11, 0x19, 0x15, 0x13, 0x11, 0x11, 0x11},  // 'N'
      {0x0E, 0x11, 0x11, 0x11, 0x11, 0x11, 0x0E},  // 'O'
      {0x1E, 0x11, 0x11, 0x1E, 0x10, 0x10, 0x10},  // 'P'
      {0x0E, 0x11, 0x11, 0x11, 0x15, 0x12, 0x1A},  // 'Q'
      {0x1E, 0x11, 0x11, 0x1E, 0x14, 0x12, 0x11},  // 'R'
      {0x0E, 0x11, 0x10, 0x0E, 0x01, 0x11, 0x0E},  // 'S'
      {0x1F, 0x04, 0x04, 0x04, 0x04, 0x04, 0x04},  // 'T'
      {0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x0E},  // 'U'
      {0x11, 0x11, 0x11, 0x11, 0x11, 0x0A, 0x04},  // 'V'
      {0x11, 0x11, 0x11, 0x15, 0x15, 0x1B, 0x11},  // 'W'
      {0x11, 0x11, 0x0A, 0x04, 0x0A, 0x11, 0x11},  // 'X'
      {0x11, 0x11, 0x0A, 0x04, 0x04, 0x04, 0x04},  // 'Y'
      {0x1F, 0x01, 0x02, 0x04, 0x08, 0x10, 0x1F},  // 'Z'
      {0x0E, 0x08, 0x08, 0x08, 0x08, 0x08, 0x0E},  // '['
      {0x10, 0x08, 0x04, 0x02, 0x01, 0x00, 0x00},  // '\\'
      {0x0E, 0x02, 0x02, 0x02, 0x02, 0x02, 0x0E},  // ']'
      {0x04, 0x0A, 0x11, 0x00, 0x00, 0x00, 0x00},  // '^'
      {0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x1F},  // '_'
      {0x08, 0x04, 0x00, 0x00, 0x00, 0x00, 0x00},  // '`'
      {0x00, 0x00, 0x0E, 0x11, 0x11, 0x13, 0x0E},  // 'a'
      {0x10, 0x10, 0x1E, 0x11, 0x11, 0x11, 0x1E},  // 'b'
      {0x00, 0x00, 0x0E, 0x10, 0x10, 0x10, 0x0E},  // 'c'
      {0x01, 0x01, 0x0F, 0x11, 0x11, 0x11, 0x0F},  // 'd'
      {0x00, 0x00, 0x0E, 0x11, 0x1F, 0x10, 0x0E},  // 'e'
      {0x06, 0x04, 0x1F, 0x04, 0x04, 0x04, 0x04},  // 'f'
      {0x00, 0x00, 0x0E, 0x11, 0x0F, 0x01, 0x0E},  // 'g'
      {0x10, 0x10, 0x1E, 0x11, 0x11, 0x11, 0x11},  // 'h'
      {0x04, 0x00, 0x04, 0x04, 0x04, 0x04, 0x04},  // 'i'
      {0x02, 0x00, 0x02, 0x02, 0x02, 0x12, 0x18},  // 'j'
      {0x10, 0x10, 0x12, 0x14, 0x18, 0x14, 0x12},  // 'k'
      {0x04, 0x04, 0x04, 0x04, 0x04, 0x04, 0x04},  // 'l'
      {0x00, 0x00, 0x1A, 0x15, 0x15, 0x11, 0x11},  // 'm'
      {0x00, 0x00, 0x1E, 0x11, 0x11, 0x11, 0x11},  // 'n'
      {0x00, 0x00, 0x0E, 0x11, 0x11, 0x11, 0x0E},  // 'o'
      {0x00, 0x00, 0x1E, 0x11, 0x1E, 0x10, 0x10},  // 'p'
      {0x00, 0x00, 0x0F, 0x11, 0x0F, 0x01, 0x01},  // 'q'
      {0x00, 0x00, 0x16, 0x18, 0x10, 0x10, 0x10},  // 'r'
      {0x00, 0x00, 0x0E, 0x10, 0x0E, 0x01, 0x0E},  // 's'
      {0x04, 0x04, 0x1F, 0x04, 0x04, 0x04, 0x0C},  // 't'
      {0x00, 0x00, 0x11, 0x11, 0x11, 0x11, 0x0E},  // 'u'
      {0x00, 0x00, 0x11, 0x11, 0x11, 0x0A, 0x04},  // 'v'
      {0x00, 0x00, 0x11, 0x11, 0x15, 0x15, 0x0A},  // 'w'
      {0x00, 0x00, 0x11, 0x0A, 0x04, 0x0A, 0x11},  // 'x'
      {0x00, 0x00, 0x11, 0x11, 0x0F, 0x01, 0x0E},  // 'y'
      {0x00, 0x00, 0x1F, 0x02, 0x04, 0x08, 0x1F},  // 'z'
      {0x06, 0x04, 0x04, 0x08, 0x04, 0x04, 0x06},  // '{'
      {0x04, 0x04, 0x04, 0x04, 0x04, 0x04, 0x04},  // '|'
      {0x0C, 0x04, 0x04, 0x02, 0x04, 0x04, 0x0C},  // '}'
      {0x00, 0x00, 0x00, 0x19, 0x13, 0x00, 0x00},  // '~'
  };
  if (code == 0x00B0) {  // degree
    const std::uint8_t g[7] = {0x0E, 0x11, 0x11, 0x0E, 0x00, 0x00, 0x00};
    for (int i = 0; i < 7; ++i) rows[i] = g[i];
    return true;
  }
  if (code == 0x2212) {  // unicode minus
    const std::uint8_t g[7] = {0x00, 0x00, 0x00, 0x1F, 0x00, 0x00, 0x00};
    for (int i = 0; i < 7; ++i) rows[i] = g[i];
    return true;
  }
  if (code == 0x00D7) {  // multiply
    const std::uint8_t g[7] = {0x00, 0x11, 0x0A, 0x04, 0x0A, 0x11, 0x00};
    for (int i = 0; i < 7; ++i) rows[i] = g[i];
    return true;
  }
  if (code == 0x00F7) {  // divide
    const std::uint8_t g[7] = {0x00, 0x04, 0x00, 0x1F, 0x00, 0x04, 0x00};
    for (int i = 0; i < 7; ++i) rows[i] = g[i];
    return true;
  }
  if (code == 0x2026) {  // ellipsis: three separated dots on the middle rows
    const std::uint8_t g[7] = {0x00, 0x00, 0x15, 0x15, 0x00, 0x00, 0x00};
    for (int i = 0; i < 7; ++i) rows[i] = g[i];
    return true;
  }
  if (code == 0x03C0) {  // pi
    const std::uint8_t g[7] = {0x1F, 0x0A, 0x0A, 0x0A, 0x0A, 0x0A, 0x00};
    for (int i = 0; i < 7; ++i) rows[i] = g[i];
    return true;
  }
  if (code < 32 || code > 126) return false;
  const std::uint8_t* src = kFont[code - 32];
  for (int i = 0; i < 7; ++i) rows[i] = src[i];
  return true;
}

constexpr int kLcdCols = 5;
constexpr int kLcdRows = 7;
constexpr int kLcdAdvance = 6;

// Cell-box width of a run: each glyph keeps a 5-column body and a 1-column
// gap, and the trailing gap is not part of the box. Used to decide whether
// a line fits. Right alignment uses the lit width instead.
inline int lcd_text_px(int glyphs, int scale, int pitch) {
  if (glyphs <= 0 || scale < 1 || pitch < 1) return 0;
  return glyphs * kLcdAdvance * scale * pitch - scale * pitch;
}

// Rightmost lit column, 0..4. -1 when the glyph has no ink (a space).
// An unknown code is drawn as a full box.
inline int lcd_glyph_right_col(unsigned code) {
  std::uint8_t rows[kLcdRows] = {};
  if (!lcd_glyph(code, rows)) return kLcdCols - 1;
  int right = -1;
  for (int row = 0; row < kLcdRows; ++row) {
    const unsigned bits = rows[row];
    for (int col = kLcdCols - 1; col >= 0; --col) {
      if ((bits & (1u << (kLcdCols - 1 - col))) == 0) continue;
      if (col > right) right = col;
      break;
    }
  }
  return right;
}

// Exclusive end of the last lit column, in unscaled glyph columns.
// Blank glyphs add nothing, so a trailing space or an empty pad column
// cannot open a gap. A cursor block is a solid kLcdCols-wide cell.
inline int lcd_ink_cols(const std::vector<unsigned>& codes, bool with_cursor, int cursor_at) {
  int ink = 0;
  const int n = static_cast<int>(codes.size());
  for (int i = 0; i < n; ++i) {
    const int right = lcd_glyph_right_col(codes[static_cast<std::size_t>(i)]);
    if (right >= 0) ink = std::max(ink, i * kLcdAdvance + right + 1);
  }
  if (with_cursor) {
    int at = cursor_at;
    if (at < 0) at = 0;
    if (at > n) at = n;
    ink = std::max(ink, at * kLcdAdvance + kLcdCols);
  }
  return ink;
}

inline int lcd_ink_px(int cols, int scale, int pitch) {
  if (cols <= 0 || scale < 1 || pitch < 1) return 0;
  return cols * scale * pitch;
}

// Largest dot-grid coordinate <= x. The grid is grid_origin + n * pitch.
inline int lcd_snap_floor(int x, int grid_origin, int pitch) {
  if (pitch < 1) pitch = 1;
  if (x <= grid_origin) return grid_origin;
  return grid_origin + ((x - grid_origin) / pitch) * pitch;
}

struct LcdAlign {
  int origin = 0;
  int right = 0;
  int ink_px = 0;
};

// Right-align a run so the last lit column ends on the dot grid.
// `margin` is the gap, in screen pixels, wanted between that column and
// `edge`. It is snapped down onto the grid, so the gap is a whole number
// of dots at every integer scale and does not grow when the window width
// is off the grid by a pixel. Every line shares that same screen edge.
inline LcdAlign lcd_place(const std::vector<unsigned>& codes, int scale, int pitch, int grid_origin,
                          int left, int edge, bool right_align, bool with_cursor, int cursor_at,
                          int margin) {
  LcdAlign out;
  if (scale < 1) scale = 1;
  if (pitch < 1) pitch = 1;
  if (margin < 0) margin = 0;
  out.ink_px = lcd_ink_px(lcd_ink_cols(codes, with_cursor, cursor_at), scale, pitch);
  if (!right_align) {
    out.origin = lcd_snap_floor(left, grid_origin, pitch);
    if (out.origin < left) out.origin = left;
    out.right = out.origin + out.ink_px;
    return out;
  }
  int limit = edge - margin;
  if (limit < left) limit = left;
  out.right = lcd_snap_floor(limit, grid_origin, pitch);
  if (out.right < left) out.right = left;
  out.origin = out.right - out.ink_px;
  if (out.origin < left) {
    out.origin = left;
  }
  return out;
}

// How far to scroll a right-aligned entry so the caret's right edge stays
// on the margin once the run is wider than the glass.
inline int lcd_scroll(int origin, int caret_px, int right_edge) {
  const int end = origin + std::max(0, caret_px);
  if (end > right_edge) return end - right_edge;
  return 0;
}

// Width reserved on the left for a leading overflow marker. The marker is one
// glyph cell, and entry glyphs are clipped to start after that cell.
inline int lcd_marker_width(int scale, int pitch) {
  if (scale < 1) scale = 1;
  if (pitch < 1) pitch = 1;
  return kLcdAdvance * scale * pitch;
}

inline int lcd_marker_text_left(int left, int scale, int pitch) {
  return left + lcd_marker_width(scale, pitch);
}

// A caret left at the end of a long entry should not drag the leading digits
// off the glass. Once the caret moves into the entry, scroll it into view.
inline int lcd_entry_scroll(int origin, int caret_px, int right_edge, bool caret_at_end) {
  if (caret_at_end && origin <= right_edge) {
    // lcd_place already pins an overflowing run to the left edge.
    return 0;
  }
  return lcd_scroll(origin, caret_px, right_edge);
}

// Huge exact integers stay exact on the tape. The LCD shows scientific
// notation once the digit run is wider than the glass.
inline std::string lcd_plain_digits(const std::string& text) {
  std::string out;
  out.reserve(text.size());
  for (char c : text) {
    if (c != ',') out.push_back(c);
  }
  return out;
}

inline std::string lcd_scientific_integer(const std::string& shown, int digits) {
  if (digits < 1) digits = 1;
  if (digits > 32) digits = 32;
  std::string body = shown;
  std::string unit;
  const auto space = body.find(' ');
  if (space != std::string::npos) {
    unit = body.substr(space);
    body = body.substr(0, space);
  }
  bool neg = false;
  if (!body.empty() && body[0] == '-') {
    neg = true;
    body.erase(body.begin());
  }
  body = lcd_plain_digits(body);
  if (body.empty()) return shown;
  for (char c : body) {
    if (c < '0' || c > '9') return shown;
  }
  std::size_t first = body.find_first_not_of('0');
  if (first == std::string::npos) return shown;
  body = body.substr(first);
  int exp = static_cast<int>(body.size()) - 1;
  std::string sig = body.substr(0, static_cast<std::size_t>(digits));
  if (static_cast<int>(sig.size()) < digits) sig.append(static_cast<std::size_t>(digits - static_cast<int>(sig.size())), '0');
  bool round_up = static_cast<int>(body.size()) > digits && body[static_cast<std::size_t>(digits)] >= '5';
  if (round_up) {
    int i = static_cast<int>(sig.size()) - 1;
    while (i >= 0 && sig[static_cast<std::size_t>(i)] == '9') {
      sig[static_cast<std::size_t>(i)] = '0';
      --i;
    }
    if (i >= 0) {
      ++sig[static_cast<std::size_t>(i)];
    } else {
      sig.insert(sig.begin(), '1');
      sig.pop_back();
      ++exp;
    }
  }
  std::string mant;
  mant.push_back(sig[0]);
  if (digits > 1 && sig.size() > 1) {
    mant.push_back('.');
    mant.append(sig, 1, std::string::npos);
    while (!mant.empty() && mant.back() == '0') mant.pop_back();
    if (!mant.empty() && mant.back() == '.') mant.pop_back();
  }
  std::string out = (neg ? "-" : "") + mant + "e" + std::to_string(exp);
  return out + unit;
}

inline bool lcd_is_wide_integer(const std::string& shown) {
  std::string body = shown;
  const auto space = body.find(' ');
  if (space != std::string::npos) {
    // Grouped binary (and any other digit groups) are not a decimal integer.
    // A unit suffix such as " m" is fine; another digit run is not.
    const std::string rest = body.substr(space + 1);
    bool grouped = !rest.empty();
    for (char c : rest) {
      if (c != ' ' && (c < '0' || c > '9')) {
        grouped = false;
        break;
      }
    }
    if (grouped) return false;
    body = body.substr(0, space);
  }
  if (!body.empty() && body[0] == '-') body.erase(body.begin());
  body = lcd_plain_digits(body);
  if (body.size() < 2) return false;
  for (char c : body) {
    if (c < '0' || c > '9') return false;
  }
  return true;
}

// Split a long LCD error onto at most two lines. The tape keeps the full text.
inline std::vector<std::string> lcd_error_lines(const std::string& error, int max_glyphs) {
  std::vector<std::string> lines;
  if (max_glyphs < 4) max_glyphs = 4;
  if (static_cast<int>(error.size()) <= max_glyphs) {
    lines.push_back(error);
    return lines;
  }
  int cut = max_glyphs;
  for (int i = max_glyphs; i > max_glyphs / 2; --i) {
    if (error[static_cast<std::size_t>(i)] == ' ') {
      cut = i;
      break;
    }
  }
  lines.push_back(error.substr(0, static_cast<std::size_t>(cut)));
  std::string rest = error.substr(static_cast<std::size_t>(cut));
  while (!rest.empty() && rest.front() == ' ') rest.erase(rest.begin());
  if (static_cast<int>(rest.size()) > max_glyphs) {
    rest = rest.substr(0, static_cast<std::size_t>(max_glyphs));
  }
  if (!rest.empty()) lines.push_back(rest);
  return lines;
}

struct LcdFit {
  std::vector<unsigned> codes;
  int scale = 1;
};

// Drop the scale until the run fits, then ellipsize once from the width budget.
// The ellipsis is one glyph (U+2026), never a split of a UTF-8 sequence.
inline LcdFit fit_lcd_glyphs(const std::vector<unsigned>& codes, int scale, int min_scale, int pitch,
                             int width) {
  LcdFit out;
  if (min_scale < 1) min_scale = 1;
  if (scale < min_scale) scale = min_scale;
  if (pitch < 1) pitch = 1;
  const int limit = std::max(kLcdAdvance * pitch, width);
  const int n = static_cast<int>(codes.size());
  while (scale > min_scale && lcd_text_px(n, scale, pitch) > limit) --scale;
  const int step = kLcdAdvance * scale * pitch;
  const int gap = scale * pitch;
  int fit = step > 0 ? (limit + gap) / step : 1;
  if (fit < 1) fit = 1;
  if (n <= fit) {
    out.codes = codes;
    out.scale = scale;
    return out;
  }
  int keep = fit - 1;
  if (keep < 0) keep = 0;
  if (keep > n) keep = n;
  out.codes.assign(codes.begin(), codes.begin() + keep);
  out.codes.push_back(0x2026);
  out.scale = scale;
  return out;
}

}  // namespace lc

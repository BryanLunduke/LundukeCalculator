// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 LCOS <lcos@lunduke.com>

#include "tapeview.hpp"

#include "eval.hpp"
#include "parse.hpp"
#include "text.hpp"
#include "units.hpp"
#include "value.hpp"

#include <gdkmm/rgba.h>
#include <glibmm/main.h>
#include <gtkmm/adjustment.h>
#include <pangomm/attributes.h>
#include <pangomm/fontdescription.h>
#include <pangomm/layoutline.h>

#include <algorithm>
#include <array>
#include <cmath>
namespace lc {

namespace {

struct Ink {
  bool dark = false;
  double paper_r = 0.965, paper_g = 0.945, paper_b = 0.894;
  double fg_r = 0.12, fg_g = 0.10, fg_b = 0.08;
  double num_r = 0.05, num_g = 0.18, num_b = 0.42;
  double name_r = 0.05, name_g = 0.32, name_b = 0.28;
  double unit_r = 0.35, unit_g = 0.32, unit_b = 0.28;
  double op_r = 0.15, op_g = 0.12, op_b = 0.10;
  double comment_r = 0.40, comment_g = 0.38, comment_b = 0.34;
  double neg_r = 0.62, neg_g = 0.08, neg_b = 0.08;
  double err_r = 0.55, err_g = 0.12, err_b = 0.10;
  double rule_r = 0.55, rule_g = 0.42, rule_b = 0.28;
};

Ink ink_from(const Glib::RefPtr<Gtk::StyleContext>&) {
  Ink ink;
  ink.dark = false;
  ink.paper_r = 0xF7 / 255.0;
  ink.paper_g = 0xF5 / 255.0;
  ink.paper_b = 0xEE / 255.0;
  ink.fg_r = 0.16;
  ink.fg_g = 0.14;
  ink.fg_b = 0.12;
  ink.num_r = 0.08;
  ink.num_g = 0.16;
  ink.num_b = 0.38;
  ink.name_r = 0.05;
  ink.name_g = 0.32;
  ink.name_b = 0.28;
  ink.unit_r = 0.38;
  ink.unit_g = 0.34;
  ink.unit_b = 0.28;
  ink.op_r = 0.18;
  ink.op_g = 0.15;
  ink.op_b = 0.12;
  ink.comment_r = 0.42;
  ink.comment_g = 0.40;
  ink.comment_b = 0.36;
  ink.neg_r = 0.62;
  ink.neg_g = 0.08;
  ink.neg_b = 0.08;
  ink.err_r = 0.55;
  ink.err_g = 0.12;
  ink.err_b = 0.10;
  ink.rule_r = 0.78;
  ink.rule_g = 0.74;
  ink.rule_b = 0.66;
  return ink;
}

enum class Tok { Plain, Num, Op, Unit, Name, Comment };

bool op_char(char c) {
  return c == '+' || c == '-' || c == '*' || c == '/' || c == '^' || c == '%' || c == '=' ||
         c == '(' || c == ')' || c == ',' || c == '&' || c == '|' || c == '<' || c == '>' || c == '~';
}

struct Run {
  Tok tok = Tok::Plain;
  int begin = 0;
  int end = 0;
};

std::vector<Run> color_runs(const std::string& text) {
  std::vector<Run> runs;
  const int n = static_cast<int>(text.size());
  int i = 0;
  while (i < n) {
    if (text[static_cast<std::size_t>(i)] == '/' && i + 1 < n && text[static_cast<std::size_t>(i + 1)] == '/') {
      runs.push_back(Run{Tok::Comment, i, n});
      break;
    }
    const unsigned char c = static_cast<unsigned char>(text[static_cast<std::size_t>(i)]);
    if (std::isspace(c)) {
      const int b = i;
      while (i < n && std::isspace(static_cast<unsigned char>(text[static_cast<std::size_t>(i)]))) ++i;
      runs.push_back(Run{Tok::Plain, b, i});
      continue;
    }
    if (std::isdigit(c) || (c == '.' && i + 1 < n && std::isdigit(static_cast<unsigned char>(text[static_cast<std::size_t>(i + 1)])))) {
      const int b = i;
      if (text[static_cast<std::size_t>(i)] == '.') ++i;
      while (i < n && std::isdigit(static_cast<unsigned char>(text[static_cast<std::size_t>(i)]))) ++i;
      if (i < n && text[static_cast<std::size_t>(i)] == '.') {
        ++i;
        while (i < n && std::isdigit(static_cast<unsigned char>(text[static_cast<std::size_t>(i)]))) ++i;
      }
      runs.push_back(Run{Tok::Num, b, i});
      continue;
    }
    if (op_char(static_cast<char>(c))) {
      runs.push_back(Run{Tok::Op, i, i + 1});
      ++i;
      continue;
    }
    if (std::isalpha(c) || c == '_' || c >= 0x80) {
      const int b = i;
      ++i;
      while (i < n) {
        const unsigned char d = static_cast<unsigned char>(text[static_cast<std::size_t>(i)]);
        if (std::isalnum(d) || d == '_' || d >= 0x80) ++i;
        else break;
      }
      const std::string word = text.substr(static_cast<std::size_t>(b), static_cast<std::size_t>(i - b));
      Tok tok = Tok::Name;
      if (known_unit(word) || known_ingredient(word)) tok = Tok::Unit;
      runs.push_back(Run{tok, b, i});
      continue;
    }
    runs.push_back(Run{Tok::Plain, i, i + 1});
    ++i;
  }
  return runs;
}

void split_result(const std::string& text, std::string& head, std::string& tail, bool& numeric, bool& negative) {
  numeric = false;
  negative = false;
  head = text;
  tail.clear();
  if (text.empty()) return;
  std::size_t i = 0;
  if (text[i] == '-') {
    negative = true;
    ++i;
  } else if (text[i] == '+') {
    ++i;
  }
  if (i >= text.size() || text[i] < '0' || text[i] > '9') return;
  const std::size_t start_digits = i;
  while (i < text.size() && ((text[i] >= '0' && text[i] <= '9') || text[i] == ',')) ++i;
  if (i < text.size() && text[i] == '/') return;
  numeric = true;
  if (i < text.size() && text[i] == '.') {
    head = text.substr(0, i);
    tail = text.substr(i);
    return;
  }
  head = text.substr(0, i);
  tail = text.substr(i);
  (void)start_digits;
}

void set_safe_text(const Glib::RefPtr<Pango::Layout>& layout, const std::string& text) {
  layout->set_text(sanitize_utf8(text));
}

// Break a grouped number after commas so a long integer wraps on a
// thousands boundary instead of in the middle of a group.
std::string wrap_grouped(const Glib::RefPtr<Pango::Layout>& layout, const std::string& shown, int text_w) {
  layout->set_width(-1);
  set_safe_text(layout, shown);
  int full = 0;
  int h = 0;
  layout->get_pixel_size(full, h);
  if (full <= text_w || shown.find(',') == std::string::npos) return shown;
  std::string out;
  std::string line;
  std::size_t i = 0;
  while (i < shown.size()) {
    const std::size_t comma = shown.find(',', i);
    std::string piece;
    if (comma == std::string::npos) {
      piece = shown.substr(i);
      i = shown.size();
    } else {
      piece = shown.substr(i, comma + 1 - i);
      i = comma + 1;
    }
    const std::string trial = line.empty() ? piece : line + piece;
    set_safe_text(layout, trial);
    int tw = 0;
    layout->get_pixel_size(tw, h);
    if (!line.empty() && tw > text_w) {
      if (!out.empty()) out.push_back('\n');
      out += line;
      line = piece;
    } else {
      line = std::move(trial);
    }
  }
  if (!line.empty()) {
    if (!out.empty()) out.push_back('\n');
    out += line;
  }
  return out;
}

int px(const Glib::RefPtr<Pango::Layout>& layout, const std::string& text) {
  set_safe_text(layout, text.empty() ? " " : text);
  int w = 0;
  int h = 0;
  layout->get_pixel_size(w, h);
  return text.empty() ? 0 : w;
}

}  // namespace

TapeView::TapeView() {
  set_shadow_type(Gtk::SHADOW_NONE);
  slot_.set_size_request(-1, 22);
  slot_.set_hexpand(true);
  slot_.signal_draw().connect([this](const Cairo::RefPtr<Cairo::Context>& cr) {
    const int w = std::max(1, slot_.get_allocated_width());
    const int h = std::max(1, slot_.get_allocated_height());
    cr->set_source_rgb(0x0F / 255.0, 0x0F / 255.0, 0x10 / 255.0);
    cr->rectangle(0, 0, w, h);
    cr->fill();
    cr->set_source_rgb(0x07 / 255.0, 0x07 / 255.0, 0x08 / 255.0);
    cr->rectangle(8, 4, w - 16, h - 4);
    cr->fill();
    return true;
  });
  scroll_.set_policy(Gtk::POLICY_AUTOMATIC, Gtk::POLICY_AUTOMATIC);
  scroll_.set_shadow_type(Gtk::SHADOW_NONE);
  scroll_.set_border_width(0);
  body_.set_spacing(0);
  scroll_.set_propagate_natural_width(false);
  scroll_.set_propagate_natural_height(false);
  canvas_.set_hexpand(true);
  canvas_.set_vexpand(true);
  canvas_.add_events(Gdk::BUTTON_PRESS_MASK | Gdk::BUTTON_RELEASE_MASK | Gdk::POINTER_MOTION_MASK |
                     Gdk::LEAVE_NOTIFY_MASK);
  canvas_.signal_draw().connect(sigc::mem_fun(*this, &TapeView::on_draw_canvas));
  canvas_.signal_button_press_event().connect([this](GdkEventButton* event) { return on_press(event); });
  canvas_.signal_button_release_event().connect([this](GdkEventButton* event) { return on_release(event); });
  canvas_.signal_motion_notify_event().connect([this](GdkEventMotion* event) { return on_motion(event); });
  canvas_.signal_leave_notify_event().connect([this](GdkEventCrossing*) {
    hover_ = -1;
    canvas_.queue_draw();
    return false;
  });
  canvas_.signal_size_allocate().connect([this](Gtk::Allocation&) { refresh(); });
  scroll_.add(canvas_);
  body_.pack_start(slot_, Gtk::PACK_SHRINK);
  body_.pack_start(scroll_, Gtk::PACK_EXPAND_WIDGET);
  add(body_);
  set_size_request(240, 80);
  mono_ = Pango::FontDescription("DejaVu Sans Mono");
  mono_.set_size(8 * PANGO_SCALE);
  head_font_ = Pango::FontDescription("DejaVu Sans");
  head_font_.set_size(9 * PANGO_SCALE);
  head_font_.set_weight(Pango::WEIGHT_BOLD);
}

void TapeView::ensure_layout() {
  if (fonts_ready_ && layout_) return;
  layout_ = canvas_.create_pango_layout("");
  layout_->set_font_description(mono_);
  set_safe_text(layout_, "0");
  int w = 0;
  int h = 0;
  layout_->get_pixel_size(w, h);
  cached_digit_w_ = std::max(6, w);
  line_h_ = std::max(10, h);
  rule_pitch_ = line_h_ + 4;
  fonts_ready_ = true;
}

void TapeView::bind(Tape* tape, const Settings* settings) {
  tape_ = tape;
  settings_ = settings;
  refresh();
}

void TapeView::set_editing(int index) {
  editing_ = index;
  canvas_.queue_draw();
}

void TapeView::restyle() {
  slot_.queue_draw();
  canvas_.queue_draw();
}

void TapeView::refresh() {
  if (refreshing_) return;
  refreshing_ = true;
  ensure_layout();
  // Lay out against the canvas that will be painted. A 240 px floor made a
  // narrower pane place results past the right edge.
  int width = canvas_.get_allocated_width();
  if (width < 2) width = 240;
  layout_width_ = width;
  layout_rows(width);
  const int height = std::max(160, static_cast<int>(content_h_));
  if (height != requested_h_) {
    requested_h_ = height;
    canvas_.set_size_request(-1, height);
  }
  canvas_.queue_draw();
  refreshing_ = false;
}

void TapeView::scroll_to_bottom() {
  Glib::signal_idle().connect_once([this] {
    auto adj = scroll_.get_vadjustment();
    if (adj) adj->set_value(adj->get_upper());
  });
}

void TapeView::layout_rows(int width) {
  rows_.clear();
  ensure_layout();
  // The first line sits below the torn edge, on the ruled pitch.
  const double top = 16;
  double y = top;
  if (!tape_) {
    content_h_ = top + 40;
    return;
  }
  const int text_w = std::max(80, width - 56);
  const bool fraction = settings_ && settings_->fraction;
  const int digits = settings_ ? settings_->digits : 20;
  const bool grouping = !settings_ || settings_->group_digits;
  layout_->set_font_description(mono_);
  layout_->set_width(-1);
  int max_head = 0;
  int max_tail = 0;
  for (int i = 0; i < static_cast<int>(tape_->lines.size()); ++i) {
    const TapeLine& line = tape_->lines[static_cast<std::size_t>(i)];
    Row row;
    row.index = i;
    if (line.kind == LineKind::Blank) {
      row.y = y;
      row.h = rule_pitch_;
      y += row.h;
      rows_.push_back(std::move(row));
      continue;
    }
    if (line.kind == LineKind::Heading) {
      layout_->set_font_description(head_font_);
      set_safe_text(layout_, line.input.empty() ? " " : line.input);
      int w = 0;
      int h = 0;
      layout_->get_pixel_size(w, h);
      row.y = y;
      row.expr_x = 44;
      row.expr_y = y;
      row.expr_w = w;
      row.expr_h = h;
      row.h = std::max(rule_pitch_, h + 4);
      y += row.h;
      rows_.push_back(std::move(row));
      layout_->set_font_description(mono_);
      continue;
    }
    layout_->set_width(text_w * PANGO_SCALE);
    layout_->set_wrap(Pango::WRAP_WORD_CHAR);
    set_safe_text(layout_, line.input.empty() ? std::string(" ") : line.input);
    int ew = 0;
    int eh = 0;
    layout_->get_pixel_size(ew, eh);
    const int wrapped_expr_lines = std::max(1, layout_->get_line_count());
    std::string shown;
    if (!line.error.empty()) shown = line.error;
    else if (line.kind == LineKind::Comment) shown.clear();
    else if (line.kind == LineKind::Rpn && line.result.ok()) {
      shown = line.result.format(fraction, digits);
      if (grouping) shown = group_digits(shown);
    }
    else if (line.result.ok()) {
      // The paper keeps the exact value. Programmer base and word size are
      // applied on the LCD and the base rows, not by rewriting the tape.
      shown = line.result.format(fraction, digits);
      if (grouping) shown = group_digits(shown);
    }
    // Stay clear of the red margin and the pane edge.
    const int result_budget = std::max(80, width - 72);
    if (shown.find(',') != std::string::npos) shown = wrap_grouped(layout_, shown, result_budget);
    row.result_text = shown;
    split_result(shown, row.result_head, row.result_tail, row.numeric, row.negative);
    layout_->set_width(-1);
    const int full_w = px(layout_, shown.empty() ? " " : shown);
    row.wrapped = shown.find('\n') != std::string::npos || (!shown.empty() && full_w > text_w);
    int wrapped_h = eh;
    if (row.wrapped) {
      const bool grouped = shown.find('\n') != std::string::npos;
      layout_->set_width(grouped ? -1 : text_w * PANGO_SCALE);
      layout_->set_wrap(grouped ? Pango::WRAP_WORD : Pango::WRAP_WORD_CHAR);
      layout_->set_alignment(Pango::ALIGN_RIGHT);
      set_safe_text(layout_, shown);
      int ww = 0;
      layout_->get_pixel_size(ww, wrapped_h);
      layout_->set_width(-1);
      layout_->set_wrap(Pango::WRAP_WORD);
      layout_->set_alignment(Pango::ALIGN_LEFT);
    }
    const int hw = row.wrapped ? text_w : (row.numeric ? px(layout_, row.result_head) : full_w);
    const int tw = row.wrapped || !row.numeric ? 0 : px(layout_, row.result_tail.empty() ? " " : row.result_tail);
    max_head = std::max(max_head, hw);
    max_tail = std::max(max_tail, tw);
    row.y = y;
    row.expr_x = 44;
    row.expr_y = y;
    row.expr_w = ew;
    // One ledger slot per wrapped line, so paint and rules share a pitch.
    const int measured_lines = wrapped_expr_lines;
    row.expr_h = measured_lines * line_h_;
    row.res_h = row.wrapped ? std::max(line_h_, wrapped_h) : eh;
    const int expr_lines = wrapped_expr_lines;
    const int res_lines =
        shown.empty() ? 0 : std::max(1, (static_cast<int>(row.res_h) + line_h_ - 1) / line_h_);
    row.h = (expr_lines + res_lines) * rule_pitch_;
    if (!line.suggestion.empty() && !line.error.empty()) {
      set_safe_text(layout_, "Did you mean " + line.suggestion + "?");
      int sw = 0;
      int sh = 0;
      layout_->get_pixel_size(sw, sh);
      row.has_hint = true;
      row.hint_w = sw + 12;
      row.hint_h = sh + 4;
      row.h += row.hint_h + 4;
    }
    auto spans = line.kind == LineKind::Comment ? std::vector<NumSpan>{} : number_spans(line.input);
    layout_->set_width(-1);
    double cx = row.expr_x;
    int cursor = 0;
    for (const NumSpan& span : spans) {
      if (span.begin > cursor) {
        cx += px(layout_, line.input.substr(static_cast<std::size_t>(cursor),
                                           static_cast<std::size_t>(span.begin - cursor)));
      }
      const std::string lit = line.input.substr(static_cast<std::size_t>(span.begin),
                                                static_cast<std::size_t>(span.end - span.begin));
      const int nw = std::max(8, px(layout_, lit));
      NumHit hit;
      hit.begin = span.begin;
      hit.end = span.end;
      hit.x = cx;
      hit.w = nw;
      row.nums.push_back(hit);
      cx += nw;
      cursor = span.end;
    }
    y += row.h;
    rows_.push_back(std::move(row));
  }
  const double col = std::max(120.0, width - 16.0 - max_tail);
  for (Row& row : rows_) {
    if (!tape_ || row.index < 0 || row.index >= static_cast<int>(tape_->lines.size())) continue;
    const TapeLine& line = tape_->lines[static_cast<std::size_t>(row.index)];
    if (line.kind == LineKind::Heading || line.kind == LineKind::Blank || line.kind == LineKind::Comment) continue;
    layout_->set_width(-1);
    if (row.numeric && line.error.empty()) {
      const int hw = px(layout_, row.result_head);
      const int tw = px(layout_, row.result_tail.empty() ? " " : row.result_tail);
      double x = col - hw;
      // Keep the decimal column when it fits. A long integer otherwise stays
      // on the paper instead of sliding off the left edge.
      if (x < 44.0 || x + hw + tw > width - 12.0) {
        x = std::max(44.0, width - 12.0 - (hw + tw));
      }
      row.res_x = x;
      const int expr_lines = std::max(1, (static_cast<int>(row.expr_h) + line_h_ - 1) / line_h_);
      row.res_y = row.expr_y + expr_lines * rule_pitch_;
      row.res_w = hw + tw;
    } else if (!row.result_text.empty()) {
      const int rw = px(layout_, row.result_text);
      row.res_w = std::min(rw, text_w);
      row.res_x = std::max(44.0, width - 16.0 - row.res_w);
      const int expr_lines = std::max(1, (static_cast<int>(row.expr_h) + line_h_ - 1) / line_h_);
      row.res_y = row.expr_y + expr_lines * rule_pitch_;
    }
    if (row.has_hint) {
      row.hint_x = 44;
      row.hint_y = row.res_y + row.res_h + 2;
    }
  }
  content_h_ = std::max(top + 36, y + 16);
}

int TapeView::row_at(double y) const {
  for (const Row& row : rows_) {
    if (y >= row.y && y < row.y + row.h) return row.index;
  }
  return -1;
}

bool TapeView::on_draw_canvas(const Cairo::RefPtr<Cairo::Context>& cr) {
  ensure_layout();
  const int width = std::max(2, canvas_.get_allocated_width());
  if (width != layout_width_) {
    layout_width_ = width;
    layout_rows(width);
  }
  const int height = std::max(2, canvas_.get_allocated_height());
  const double H = std::min(8000.0, std::max(static_cast<double>(height), content_h_));
  const Ink ink = ink_from(get_style_context());

  cr->set_source_rgb(0x12 / 255.0, 0x13 / 255.0, 0x14 / 255.0);
  cr->rectangle(0, 0, width, H);
  cr->fill();
  cr->set_source_rgb(ink.paper_r, ink.paper_g, ink.paper_b);
  cr->rectangle(6, 0, width - 12, H);
  cr->fill();

  // Torn receipt edge under the slot.
  cr->set_source_rgb(ink.paper_r, ink.paper_g, ink.paper_b);
  cr->move_to(6, 8);
  for (int x = 6; x < width - 6; x += 6) {
    cr->line_to(x + 3, 2);
    cr->line_to(x + 6, 8);
  }
  cr->line_to(width - 6, 0);
  cr->line_to(6, 0);
  cr->close_path();
  cr->fill();
  cr->set_source_rgba(0.55, 0.52, 0.46, 0.35);
  cr->move_to(6, 8);
  for (int x = 6; x < width - 6; x += 6) {
    cr->line_to(x + 3, 2);
    cr->line_to(x + 6, 8);
  }
  cr->set_line_width(1);
  cr->stroke();

  cr->set_source_rgba(ink.rule_r, ink.rule_g, ink.rule_b, 0.55);
  cr->set_line_width(0.6);
  auto rule_at = [&](double baseline) {
    if (baseline < 10 || baseline > H) return;
    cr->move_to(12, baseline);
    cr->line_to(width - 12, baseline);
  };
  double last_rule = 16 + line_h_ - 1;
  for (const Row& row : rows_) {
    if (row.expr_h > 0) {
      const int lines = std::max(1, (static_cast<int>(row.expr_h) + line_h_ - 1) / line_h_);
      for (int i = 0; i < lines; ++i) {
        const double baseline = row.expr_y + i * rule_pitch_ + line_h_ - 1;
        rule_at(baseline);
        last_rule = baseline;
      }
    } else {
      const double baseline = row.y + line_h_ - 1;
      rule_at(baseline);
      last_rule = baseline;
    }
    if (row.res_h > 0) {
      const int lines = std::max(1, (static_cast<int>(row.res_h) + line_h_ - 1) / line_h_);
      for (int i = 0; i < lines; ++i) {
        const double baseline = row.res_y + i * rule_pitch_ + line_h_ - 1;
        rule_at(baseline);
        last_rule = baseline;
      }
    }
  }
  const double rule_limit = std::min(H, 4000.0);
  for (double baseline = last_rule + rule_pitch_; baseline < rule_limit; baseline += rule_pitch_) {
    rule_at(baseline);
  }
  cr->stroke();

  cr->set_source_rgba(0.78, 0.32, 0.30, 0.85);
  cr->set_line_width(1.1);
  cr->move_to(28, 0);
  cr->line_to(28, H);
  cr->stroke();

  layout_->set_font_description(mono_);
  if (!tape_ || tape_->lines.empty()) {
    cr->set_source_rgba(ink.fg_r, ink.fg_g, ink.fg_b, 0.55);
    layout_->set_width(std::max(40, width - 56) * PANGO_SCALE);
    layout_->set_wrap(Pango::WRAP_WORD_CHAR);
    set_safe_text(layout_, "The tape is empty. Type a line and press Enter.");
    cr->move_to(44, 8);
    layout_->show_in_cairo_context(cr);
    layout_->set_width(-1);
    layout_->set_wrap(Pango::WRAP_WORD);
  }

  for (const Row& row : rows_) {
    if (row.index < 0 || !tape_ || row.index >= static_cast<int>(tape_->lines.size())) continue;
    const TapeLine& line = tape_->lines[static_cast<std::size_t>(row.index)];
    if (line.kind == LineKind::Blank) continue;
    if (row.index == hover_ || row.index == editing_) {
      cr->set_source_rgb(0xE9 / 255.0, 0xEF / 255.0, 0xE0 / 255.0);
      cr->rectangle(8, row.y, width - 16, row.h);
      cr->fill();
    }
    if (line.kind == LineKind::Heading) {
      layout_->set_font_description(head_font_);
      set_safe_text(layout_, line.input);
      cr->set_source_rgb(ink.fg_r, ink.fg_g, ink.fg_b);
      cr->move_to(row.expr_x, row.expr_y);
      layout_->show_in_cairo_context(cr);
      cr->set_source_rgba(ink.rule_r, ink.rule_g, ink.rule_b, 0.9);
      cr->set_line_width(1);
      cr->move_to(row.expr_x, row.expr_y + row.expr_h + 2);
      cr->line_to(width - 16, row.expr_y + row.expr_h + 2);
      cr->stroke();
      layout_->set_font_description(mono_);
      continue;
    }
    const int text_w = std::max(80, width - 56);
    layout_->set_width(text_w * PANGO_SCALE);
    layout_->set_wrap(Pango::WRAP_WORD_CHAR);
    layout_->set_alignment(Pango::ALIGN_LEFT);
    auto ink_rgb = [&](Tok tok) {
      if (tok == Tok::Num) return std::array<double, 3>{ink.num_r, ink.num_g, ink.num_b};
      if (tok == Tok::Op) return std::array<double, 3>{ink.op_r, ink.op_g, ink.op_b};
      if (tok == Tok::Unit) return std::array<double, 3>{ink.unit_r, ink.unit_g, ink.unit_b};
      if (tok == Tok::Name) return std::array<double, 3>{ink.name_r, ink.name_g, ink.name_b};
      if (tok == Tok::Comment) return std::array<double, 3>{ink.comment_r, ink.comment_g, ink.comment_b};
      return std::array<double, 3>{ink.fg_r, ink.fg_g, ink.fg_b};
    };
    if (line.kind == LineKind::Comment) {
      cr->set_source_rgb(ink.comment_r, ink.comment_g, ink.comment_b);
      Pango::AttrList plain;
      layout_->set_attributes(plain);
      set_safe_text(layout_, line.input);
    } else {
      Pango::AttrList attrs;
      for (const Run& run : color_runs(line.input)) {
        const auto rgb = ink_rgb(run.tok);
        auto attr = Pango::Attribute::create_attr_foreground(
            static_cast<guint16>(rgb[0] * 65535.0), static_cast<guint16>(rgb[1] * 65535.0),
            static_cast<guint16>(rgb[2] * 65535.0));
        attr.set_start_index(static_cast<guint>(run.begin));
        attr.set_end_index(static_cast<guint>(run.end));
        attrs.insert(attr);
      }
      layout_->set_attributes(attrs);
      set_safe_text(layout_, line.input.empty() ? std::string(" ") : line.input);
      cr->set_source_rgb(ink.fg_r, ink.fg_g, ink.fg_b);
    }
    // show_layout uses the top-left. Extra spacing puts each wrapped line on
    // the next ledger rule instead of Pango's tighter default leading.
    layout_->set_spacing((rule_pitch_ - line_h_) * PANGO_SCALE);
    cr->move_to(row.expr_x, row.expr_y);
    layout_->show_in_cairo_context(cr);
    layout_->set_spacing(0);
    if (!line.error.empty() && line.error_begin >= 0 && line.error_end > line.error_begin) {
      Pango::Rectangle ink_pos = layout_->index_to_pos(line.error_begin);
      Pango::Rectangle end_pos = layout_->index_to_pos(line.error_end);
      const int line_index = std::max(0, [&] {
        int found = 0;
        for (int i = 0; i < layout_->get_line_count(); ++i) {
          Glib::RefPtr<Pango::LayoutLine> one = layout_->get_line(i);
          if (one && line.error_begin >= one->get_start_index()) found = i;
        }
        return found;
      }());
      cr->set_source_rgb(ink.err_r, ink.err_g, ink.err_b);
      cr->set_line_width(1.2);
      const double uy = row.expr_y + line_index * rule_pitch_ + line_h_ - 1;
      const double x0 = row.expr_x + ink_pos.get_x() / static_cast<double>(PANGO_SCALE);
      double x1 = row.expr_x + end_pos.get_x() / static_cast<double>(PANGO_SCALE);
      if (x1 < x0 + 4) x1 = x0 + 4;
      cr->move_to(x0, uy);
      cr->line_to(x1, uy);
      cr->stroke();
    }
    Pango::AttrList plain;
    layout_->set_attributes(plain);
    layout_->set_width(-1);
    layout_->set_wrap(Pango::WRAP_WORD);
    if (row.wrapped && line.error.empty() && !row.result_text.empty()) {
      if (!line.error.empty()) cr->set_source_rgb(ink.err_r, ink.err_g, ink.err_b);
      else if (row.negative) cr->set_source_rgb(ink.neg_r, ink.neg_g, ink.neg_b);
      else cr->set_source_rgb(ink.num_r, ink.num_g, ink.num_b);
      const bool grouped = row.result_text.find('\n') != std::string::npos;
      layout_->set_width(grouped ? -1 : std::max(40, width - 56) * PANGO_SCALE);
      layout_->set_wrap(grouped ? Pango::WRAP_WORD : Pango::WRAP_WORD_CHAR);
      layout_->set_alignment(Pango::ALIGN_RIGHT);
      set_safe_text(layout_, row.result_text);
      int block_w = 0;
      int block_h = 0;
      layout_->get_pixel_size(block_w, block_h);
      // get_pixel_size is the ink width. A right-aligned layout is as wide as
      // the wrap box, so the box has to start at the paper's right margin.
      const int box_w = grouped ? block_w : std::max(40, width - 56);
      const double bx = std::max(44.0, width - 12.0 - box_w);
      cr->move_to(bx, row.res_y);
      layout_->show_in_cairo_context(cr);
      layout_->set_width(-1);
      layout_->set_wrap(Pango::WRAP_WORD);
      layout_->set_alignment(Pango::ALIGN_LEFT);
    } else if (!line.error.empty()) {
      cr->set_source_rgb(ink.err_r, ink.err_g, ink.err_b);
      layout_->set_width(std::max(40, width - 56) * PANGO_SCALE);
      layout_->set_wrap(Pango::WRAP_WORD_CHAR);
      layout_->set_alignment(Pango::ALIGN_RIGHT);
      set_safe_text(layout_, line.error);
      layout_->set_spacing((rule_pitch_ - line_h_) * PANGO_SCALE);
      // get_pixel_size is the ink width, not the wrap box. Place the box so
      // the right-aligned error ends on the paper instead of past the edge.
      const int box_w = std::max(40, width - 56);
      const double err_x = std::max(44.0, width - 12.0 - box_w);
      cr->move_to(err_x, row.res_y);
      layout_->show_in_cairo_context(cr);
      layout_->set_spacing(0);
      layout_->set_width(-1);
      layout_->set_wrap(Pango::WRAP_WORD);
      layout_->set_alignment(Pango::ALIGN_LEFT);
    } else if (!row.result_text.empty()) {
      if (row.negative) cr->set_source_rgb(ink.neg_r, ink.neg_g, ink.neg_b);
      else cr->set_source_rgb(ink.num_r, ink.num_g, ink.num_b);
      if (row.numeric) {
        set_safe_text(layout_, row.result_head);
        cr->move_to(row.res_x, row.res_y);
        layout_->show_in_cairo_context(cr);
        int hw = 0;
        int hh = 0;
        layout_->get_pixel_size(hw, hh);
        if (!row.result_tail.empty()) {
          const bool unit = row.result_tail.size() > 1 && row.result_tail[0] != '.';
          if (row.result_tail[0] == '.') {
            const auto sp = row.result_tail.find(' ');
            set_safe_text(layout_, sp == std::string::npos ? row.result_tail : row.result_tail.substr(0, sp));
            cr->move_to(row.res_x + hw, row.res_y);
            layout_->show_in_cairo_context(cr);
            int dw = 0;
            int dh = 0;
            layout_->get_pixel_size(dw, dh);
            if (sp != std::string::npos) {
              cr->set_source_rgb(ink.unit_r, ink.unit_g, ink.unit_b);
              set_safe_text(layout_, row.result_tail.substr(sp));
              cr->move_to(row.res_x + hw + dw, row.res_y);
              layout_->show_in_cairo_context(cr);
            }
          } else if (unit) {
            cr->set_source_rgb(ink.unit_r, ink.unit_g, ink.unit_b);
            set_safe_text(layout_, row.result_tail);
            cr->move_to(row.res_x + hw, row.res_y);
            layout_->show_in_cairo_context(cr);
          }
        }
      } else {
        set_safe_text(layout_, row.result_text);
        cr->move_to(row.res_x, row.res_y);
        layout_->show_in_cairo_context(cr);
      }
    }
    if (row.has_hint) {
      cr->set_source_rgba(ink.num_r, ink.num_g, ink.num_b, ink.dark ? 0.28 : 0.12);
      cr->rectangle(row.hint_x, row.hint_y, row.hint_w, row.hint_h);
      cr->fill();
      cr->set_source_rgb(ink.num_r, ink.num_g, ink.num_b);
      set_safe_text(layout_, "Did you mean " + line.suggestion + "?");
      cr->move_to(row.hint_x + 6, row.hint_y + 2);
      layout_->show_in_cairo_context(cr);
    }
    if (row.index == hover_) {
      cr->set_source_rgba(ink.num_r, ink.num_g, ink.num_b, 0.45);
      cr->set_line_width(1);
      for (const NumHit& num : row.nums) {
        cr->move_to(num.x, row.expr_y + row.expr_h - 1);
        cr->line_to(num.x + num.w, row.expr_y + row.expr_h - 1);
      }
      cr->stroke();
    }
  }
  return true;
}

bool TapeView::on_press(GdkEventButton* event) {
  press_x_ = event->x;
  press_y_ = event->y;
  dragging_ = false;
  press_line_ = -1;
  press_num_ = false;
  press_result_ = false;
  for (const Row& row : rows_) {
    if (event->y < row.y || event->y >= row.y + row.h) continue;
    press_line_ = row.index;
    if (row.has_hint && event->x >= row.hint_x && event->x <= row.hint_x + row.hint_w &&
        event->y >= row.hint_y && event->y <= row.hint_y + row.hint_h) {
      signal_accept_suggestion.emit(row.index);
      press_line_ = -1;
      return true;
    }
    if (event->y >= row.res_y - 2 && event->y < row.res_y + row.res_h + 2) press_result_ = true;
    for (const NumHit& num : row.nums) {
      if (event->x >= num.x - 2 && event->x <= num.x + num.w + 2 && event->y < row.res_y) {
        press_num_ = true;
        scrub_span_ = NumSpan{num.begin, num.end};
        if (tape_ && row.index < static_cast<int>(tape_->lines.size())) {
          scrub_origin_ = tape_->lines[static_cast<std::size_t>(row.index)].input;
        }
        break;
      }
    }
    break;
  }
  return true;
}

bool TapeView::on_motion(GdkEventMotion* event) {
  if (!(event->state & GDK_BUTTON1_MASK)) {
    const int h = row_at(event->y);
    if (h != hover_) {
      hover_ = h;
      canvas_.queue_draw();
    }
    return true;
  }
  if (press_line_ < 0 || !press_num_) return true;
  if (!dragging_ && std::abs(event->x - press_x_) < 4) return true;
  dragging_ = true;
  const int sens = (event->state & GDK_SHIFT_MASK) ? 3 : 8;
  const int steps = static_cast<int>((event->x - press_x_) / sens);
  const std::string text = nudge_span(scrub_origin_, scrub_span_, steps);
  signal_scrub.emit(press_line_, text);
  return true;
}

bool TapeView::on_release(GdkEventButton* event) {
  (void)event;
  if (dragging_) {
    dragging_ = false;
    signal_scrub_done.emit();
    return true;
  }
  if (press_line_ < 0 || !tape_) return true;
  if (press_result_) {
    const TapeLine& line = tape_->lines[static_cast<std::size_t>(press_line_)];
    if (line.error.empty() && line.result.ok()) {
      const bool fraction = settings_ && settings_->fraction;
      const int digits = settings_ ? settings_->digits : 20;
      signal_copy.emit(line.result.edit_text(fraction, digits));
    }
    return true;
  }
  if (press_line_ >= 0 && press_line_ < static_cast<int>(tape_->lines.size())) {
    const LineKind kind = tape_->lines[static_cast<std::size_t>(press_line_)].kind;
    if (kind == LineKind::Blank) return true;
  }
  signal_edit_line.emit(press_line_);
  return true;
}

}  // namespace lc

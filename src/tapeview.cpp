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
#include <pangomm/fontdescription.h>

#include <algorithm>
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

double lum(double r, double g, double b) {
  return 0.2126 * r + 0.7152 * g + 0.0722 * b;
}

Ink ink_from(const Glib::RefPtr<Gtk::StyleContext>& ctx) {
  Ink ink;
  Gdk::RGBA bg;
  Gdk::RGBA fg;
  const bool got_bg = ctx && ctx->lookup_color("theme_bg_color", bg);
  const bool got_fg = ctx && ctx->lookup_color("theme_fg_color", fg);
  if (!got_bg) bg.set_rgba(0.94, 0.94, 0.92, 1);
  if (!got_fg) fg.set_rgba(0.12, 0.12, 0.12, 1);
  ink.dark = lum(bg.get_red(), bg.get_green(), bg.get_blue()) < 0.45;
  if (ink.dark) {
    ink.paper_r = std::min(1.0, bg.get_red() + 0.04);
    ink.paper_g = std::min(1.0, bg.get_green() + 0.04);
    ink.paper_b = std::min(1.0, bg.get_blue() + 0.045);
    ink.fg_r = fg.get_red();
    ink.fg_g = fg.get_green();
    ink.fg_b = fg.get_blue();
    ink.num_r = std::min(1.0, fg.get_red() * 0.75 + 0.25);
    ink.num_g = std::min(1.0, fg.get_green() * 0.85 + 0.20);
    ink.num_b = std::min(1.0, fg.get_blue() * 0.55 + 0.55);
    ink.name_r = std::min(1.0, fg.get_red() * 0.55 + 0.15);
    ink.name_g = std::min(1.0, fg.get_green() * 0.70 + 0.35);
    ink.name_b = std::min(1.0, fg.get_blue() * 0.70 + 0.20);
    ink.unit_r = fg.get_red() * 0.65 + ink.paper_r * 0.35;
    ink.unit_g = fg.get_green() * 0.65 + ink.paper_g * 0.35;
    ink.unit_b = fg.get_blue() * 0.65 + ink.paper_b * 0.35;
    ink.op_r = fg.get_red();
    ink.op_g = fg.get_green();
    ink.op_b = fg.get_blue();
    ink.comment_r = fg.get_red() * 0.55 + ink.paper_r * 0.45;
    ink.comment_g = fg.get_green() * 0.55 + ink.paper_g * 0.45;
    ink.comment_b = fg.get_blue() * 0.55 + ink.paper_b * 0.45;
    ink.neg_r = 1.0;
    ink.neg_g = 0.45;
    ink.neg_b = 0.42;
    ink.err_r = 1.0;
    ink.err_g = 0.55;
    ink.err_b = 0.45;
    ink.rule_r = fg.get_red() * 0.25 + ink.paper_r * 0.75;
    ink.rule_g = fg.get_green() * 0.25 + ink.paper_g * 0.75;
    ink.rule_b = fg.get_blue() * 0.25 + ink.paper_b * 0.75;
  } else {
    ink.paper_r = 0.90 * 0.965 + 0.10 * bg.get_red();
    ink.paper_g = 0.90 * 0.945 + 0.10 * bg.get_green();
    ink.paper_b = 0.90 * 0.894 + 0.10 * bg.get_blue();
    ink.fg_r = 0.10;
    ink.fg_g = 0.09;
    ink.fg_b = 0.08;
    ink.num_r = 0.04;
    ink.num_g = 0.16;
    ink.num_b = 0.40;
    ink.name_r = 0.02;
    ink.name_g = 0.32;
    ink.name_b = 0.26;
    ink.unit_r = 0.38;
    ink.unit_g = 0.34;
    ink.unit_b = 0.28;
    ink.neg_r = 0.62;
    ink.neg_g = 0.07;
    ink.neg_b = 0.06;
  }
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

// Break a grouped number after commas so a long integer wraps on a
// thousands boundary instead of in the middle of a group.
std::string wrap_grouped(const Glib::RefPtr<Pango::Layout>& layout, const std::string& shown, int text_w) {
  layout->set_width(-1);
  layout->set_text(shown);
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
    layout->set_text(trial);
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
  layout->set_text(text.empty() ? " " : text);
  int w = 0;
  int h = 0;
  layout->get_pixel_size(w, h);
  return text.empty() ? 0 : w;
}

}  // namespace

TapeView::TapeView() {
  set_shadow_type(Gtk::SHADOW_IN);
  scroll_.set_policy(Gtk::POLICY_AUTOMATIC, Gtk::POLICY_AUTOMATIC);
  scroll_.set_shadow_type(Gtk::SHADOW_NONE);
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
  scroll_.add(canvas_);
  add(scroll_);
  set_size_request(160, 80);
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
  layout_->set_text("0");
  int w = 0;
  int h = 0;
  layout_->get_pixel_size(w, h);
  cached_digit_w_ = std::max(6, w);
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

void TapeView::refresh() {
  ensure_layout();
  const int width = std::max(canvas_.get_allocated_width(), 240);
  layout_rows(width);
  const int height = std::max(160, static_cast<int>(content_h_));
  if (height != requested_h_) {
    requested_h_ = height;
    canvas_.set_size_request(-1, height);
  }
  canvas_.queue_draw();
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
  // The first line sits at the top of the paper. A few pixels keep it off the frame.
  const double top = 8;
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
      row.h = 14;
      y += row.h;
      rows_.push_back(std::move(row));
      continue;
    }
    if (line.kind == LineKind::Heading) {
      layout_->set_font_description(head_font_);
      layout_->set_text(line.input.empty() ? " " : line.input);
      int w = 0;
      int h = 0;
      layout_->get_pixel_size(w, h);
      row.y = y;
      row.expr_x = 44;
      row.expr_y = y + 6;
      row.expr_w = w;
      row.expr_h = h;
      row.h = h + 16;
      y += row.h;
      rows_.push_back(std::move(row));
      layout_->set_font_description(mono_);
      continue;
    }
    layout_->set_width(text_w * PANGO_SCALE);
    layout_->set_wrap(Pango::WRAP_WORD_CHAR);
    layout_->set_text(line.input.empty() ? std::string(" ") : line.input);
    int ew = 0;
    int eh = 0;
    layout_->get_pixel_size(ew, eh);
    std::string shown;
    if (!line.error.empty()) shown = line.error;
    else if (line.kind == LineKind::Comment) shown.clear();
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
      layout_->set_text(shown);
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
    row.expr_y = y + 4;
    row.expr_w = ew;
    row.expr_h = eh;
    row.res_h = row.wrapped ? wrapped_h : eh;
    row.h = 8 + eh + (shown.empty() ? 0 : row.res_h) + 8;
    if (!line.suggestion.empty() && !line.error.empty()) {
      layout_->set_text("Did you mean " + line.suggestion + "?");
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
      row.res_y = row.expr_y + row.expr_h + 1;
      row.res_w = hw + tw;
    } else if (!row.result_text.empty()) {
      const int rw = px(layout_, row.result_text);
      row.res_w = std::min(rw, text_w);
      row.res_x = std::max(44.0, width - 16.0 - row.res_w);
      row.res_y = row.expr_y + row.expr_h + 1;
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
  const int height = std::max(2, canvas_.get_allocated_height());
  const double H = std::min(8000.0, std::max(static_cast<double>(height), content_h_));
  const Ink ink = ink_from(get_style_context());

  cr->set_source_rgb(ink.paper_r, ink.paper_g, ink.paper_b);
  cr->rectangle(0, 0, width, H);
  cr->fill();

  cr->set_source_rgba(ink.rule_r, ink.rule_g, ink.rule_b, ink.dark ? 0.35 : 0.28);
  const double rule_limit = std::min(H, 4000.0);
  for (double y = 10; y < rule_limit; y += 22) {
    cr->move_to(8, y);
    cr->line_to(width - 6, y);
  }
  cr->set_line_width(0.6);
  cr->stroke();

  cr->set_source_rgba(ink.neg_r, ink.neg_g, ink.neg_b, 0.85);
  cr->set_line_width(1.2);
  cr->move_to(34, 0);
  cr->line_to(34, H);
  cr->stroke();

  layout_->set_font_description(mono_);
  if (!tape_ || tape_->lines.empty()) {
    cr->set_source_rgba(ink.fg_r, ink.fg_g, ink.fg_b, 0.55);
    layout_->set_width(std::max(40, width - 56) * PANGO_SCALE);
    layout_->set_wrap(Pango::WRAP_WORD_CHAR);
    layout_->set_text("The tape is empty. Type a line and press Enter.");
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
      cr->set_source_rgba(ink.fg_r, ink.fg_g, ink.fg_b, row.index == editing_ ? 0.14 : 0.08);
      cr->rectangle(4, row.y, width - 8, row.h);
      cr->fill();
    }
    if (line.kind == LineKind::Heading) {
      layout_->set_font_description(head_font_);
      layout_->set_text(line.input);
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
    layout_->set_width(-1);
    double x = row.expr_x;
    if (line.kind == LineKind::Comment) {
      cr->set_source_rgb(ink.comment_r, ink.comment_g, ink.comment_b);
      layout_->set_text(line.input);
      cr->move_to(x, row.expr_y);
      layout_->show_in_cairo_context(cr);
      continue;
    }
    for (const Run& run : color_runs(line.input)) {
      const std::string piece = line.input.substr(static_cast<std::size_t>(run.begin),
                                                 static_cast<std::size_t>(run.end - run.begin));
      if (run.tok == Tok::Num) cr->set_source_rgb(ink.num_r, ink.num_g, ink.num_b);
      else if (run.tok == Tok::Op) cr->set_source_rgb(ink.op_r, ink.op_g, ink.op_b);
      else if (run.tok == Tok::Unit) cr->set_source_rgb(ink.unit_r, ink.unit_g, ink.unit_b);
      else if (run.tok == Tok::Name) cr->set_source_rgb(ink.name_r, ink.name_g, ink.name_b);
      else if (run.tok == Tok::Comment) cr->set_source_rgb(ink.comment_r, ink.comment_g, ink.comment_b);
      else cr->set_source_rgb(ink.fg_r, ink.fg_g, ink.fg_b);
      layout_->set_text(piece);
      cr->move_to(x, row.expr_y);
      layout_->show_in_cairo_context(cr);
      int w = 0;
      int h = 0;
      layout_->get_pixel_size(w, h);
      if (!line.error.empty() && line.error_begin >= 0 && run.end > line.error_begin && run.begin < line.error_end) {
        const int from = std::max(run.begin, line.error_begin);
        const int to = std::min(run.end, line.error_end);
        const int pre = px(layout_, line.input.substr(static_cast<std::size_t>(run.begin),
                                                      static_cast<std::size_t>(from - run.begin)));
        const int uw = px(layout_, line.input.substr(static_cast<std::size_t>(from),
                                                     static_cast<std::size_t>(to - from)));
        cr->set_source_rgb(ink.err_r, ink.err_g, ink.err_b);
        cr->set_line_width(1.2);
        const double uy = row.expr_y + row.expr_h - 1;
        cr->move_to(x + pre, uy);
        cr->line_to(x + pre + std::max(4, uw), uy);
        cr->stroke();
      }
      x += w;
    }
    if (row.wrapped && !row.result_text.empty()) {
      if (!line.error.empty()) cr->set_source_rgb(ink.err_r, ink.err_g, ink.err_b);
      else if (row.negative) cr->set_source_rgb(ink.neg_r, ink.neg_g, ink.neg_b);
      else cr->set_source_rgb(ink.num_r, ink.num_g, ink.num_b);
      const bool grouped = row.result_text.find('\n') != std::string::npos;
      layout_->set_width(grouped ? -1 : std::max(40, width - 56) * PANGO_SCALE);
      layout_->set_wrap(grouped ? Pango::WRAP_WORD : Pango::WRAP_WORD_CHAR);
      layout_->set_alignment(Pango::ALIGN_RIGHT);
      layout_->set_text(row.result_text);
      int block_w = 0;
      int block_h = 0;
      layout_->get_pixel_size(block_w, block_h);
      const double bx = std::max(44.0, width - 12.0 - block_w);
      cr->move_to(bx, row.res_y);
      layout_->show_in_cairo_context(cr);
      layout_->set_width(-1);
      layout_->set_wrap(Pango::WRAP_WORD);
      layout_->set_alignment(Pango::ALIGN_LEFT);
    } else if (!line.error.empty()) {
      cr->set_source_rgb(ink.err_r, ink.err_g, ink.err_b);
      layout_->set_text(line.error);
      cr->move_to(row.res_x, row.res_y);
      layout_->show_in_cairo_context(cr);
    } else if (!row.result_text.empty()) {
      if (row.negative) cr->set_source_rgb(ink.neg_r, ink.neg_g, ink.neg_b);
      else cr->set_source_rgb(ink.num_r, ink.num_g, ink.num_b);
      if (row.numeric) {
        layout_->set_text(row.result_head);
        cr->move_to(row.res_x, row.res_y);
        layout_->show_in_cairo_context(cr);
        int hw = 0;
        int hh = 0;
        layout_->get_pixel_size(hw, hh);
        if (!row.result_tail.empty()) {
          const bool unit = row.result_tail.size() > 1 && row.result_tail[0] != '.';
          if (row.result_tail[0] == '.') {
            const auto sp = row.result_tail.find(' ');
            layout_->set_text(sp == std::string::npos ? row.result_tail : row.result_tail.substr(0, sp));
            cr->move_to(row.res_x + hw, row.res_y);
            layout_->show_in_cairo_context(cr);
            int dw = 0;
            int dh = 0;
            layout_->get_pixel_size(dw, dh);
            if (sp != std::string::npos) {
              cr->set_source_rgb(ink.unit_r, ink.unit_g, ink.unit_b);
              layout_->set_text(row.result_tail.substr(sp));
              cr->move_to(row.res_x + hw + dw, row.res_y);
              layout_->show_in_cairo_context(cr);
            }
          } else if (unit) {
            cr->set_source_rgb(ink.unit_r, ink.unit_g, ink.unit_b);
            layout_->set_text(row.result_tail);
            cr->move_to(row.res_x + hw, row.res_y);
            layout_->show_in_cairo_context(cr);
          }
        }
      } else {
        layout_->set_text(row.result_text);
        cr->move_to(row.res_x, row.res_y);
        layout_->show_in_cairo_context(cr);
      }
    }
    if (row.has_hint) {
      cr->set_source_rgba(ink.num_r, ink.num_g, ink.num_b, ink.dark ? 0.28 : 0.12);
      cr->rectangle(row.hint_x, row.hint_y, row.hint_w, row.hint_h);
      cr->fill();
      cr->set_source_rgb(ink.num_r, ink.num_g, ink.num_b);
      layout_->set_text("Did you mean " + line.suggestion + "?");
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

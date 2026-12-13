// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 LCOS <lcos@lunduke.com>

#include "tapeview.hpp"

#include "parse.hpp"

#include <glibmm/main.h>
#include <gtkmm/adjustment.h>
#include <pangomm/fontdescription.h>

#include <algorithm>
#include <cmath>

namespace lc {

namespace {

unsigned fiber(int x, int y) {
  unsigned n = static_cast<unsigned>(x) * 374761393u + static_cast<unsigned>(y) * 668265263u;
  n = (n ^ (n >> 13)) * 1274126177u;
  return n;
}

}  // namespace

TapeView::TapeView() {
  set_label("Paper Tape");
  set_shadow_type(Gtk::SHADOW_IN);
  scroll_.set_policy(Gtk::POLICY_AUTOMATIC, Gtk::POLICY_AUTOMATIC);
  scroll_.set_shadow_type(Gtk::SHADOW_NONE);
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
  set_size_request(220, 120);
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
  const double header = 78;
  double y = header;
  if (!tape_) {
    content_h_ = header + 40;
    return;
  }
  auto layout = canvas_.create_pango_layout("");
  Pango::FontDescription font("DejaVu Sans Mono");
  font.set_size(11 * PANGO_SCALE);
  layout->set_font_description(font);
  const int text_w = std::max(80, width - 56);
  const bool fraction = settings_ && settings_->fraction;
  const int digits = settings_ ? settings_->digits : 20;
  for (int i = 0; i < static_cast<int>(tape_->lines.size()); ++i) {
    const TapeLine& line = tape_->lines[static_cast<std::size_t>(i)];
    layout->set_width(text_w * PANGO_SCALE);
    layout->set_wrap(Pango::WRAP_WORD_CHAR);
    layout->set_text(line.input.empty() ? std::string(" ") : line.input);
    int ew = 0;
    int eh = 0;
    layout->get_pixel_size(ew, eh);
    std::string shown = line.error.empty() ? line.result.format(fraction, digits) : line.error;
    if (shown.empty()) shown = " ";
    layout->set_text(shown);
    int rw = 0;
    int rh = 0;
    layout->get_pixel_size(rw, rh);
    Row row;
    row.index = i;
    row.y = y;
    row.expr_x = 44;
    row.expr_y = y + 4;
    row.expr_w = ew;
    row.expr_h = eh;
    row.res_h = rh;
    row.res_w = std::min(rw, text_w);
    row.res_x = std::max(44.0, width - 16.0 - row.res_w);
    row.res_y = row.expr_y + eh + 1;
    row.h = 8 + eh + rh + 8;
    auto spans = number_spans(line.input);
    // Approximate hit boxes along the first expression line. Good enough to grab a number.
    layout->set_width(-1);
    layout->set_wrap(Pango::WRAP_WORD_CHAR);
    double cx = row.expr_x;
    int cursor = 0;
    for (const NumSpan& span : spans) {
      if (span.begin > cursor) {
        layout->set_text(line.input.substr(static_cast<std::size_t>(cursor),
                                           static_cast<std::size_t>(span.begin - cursor)));
        int pw = 0;
        int ph = 0;
        layout->get_pixel_size(pw, ph);
        cx += pw;
      }
      const std::string lit = line.input.substr(static_cast<std::size_t>(span.begin),
                                                static_cast<std::size_t>(span.end - span.begin));
      layout->set_text(lit);
      int nw = 0;
      int nh = 0;
      layout->get_pixel_size(nw, nh);
      NumHit hit;
      hit.begin = span.begin;
      hit.end = span.end;
      hit.x = cx;
      hit.w = std::max(8, nw);
      row.nums.push_back(hit);
      cx += nw;
      cursor = span.end;
    }
    y += row.h;
    rows_.push_back(std::move(row));
  }
  content_h_ = std::max(header + 80, y + 28);
}

int TapeView::row_at(double y) const {
  for (const Row& row : rows_) {
    if (y >= row.y && y < row.y + row.h) return row.index;
  }
  return -1;
}

bool TapeView::on_draw_canvas(const Cairo::RefPtr<Cairo::Context>& cr) {
  int width = std::max(2, canvas_.get_allocated_width());
  int height = std::max(2, canvas_.get_allocated_height());
  const double H = std::min(8000.0, std::max(static_cast<double>(height), content_h_));

  cr->set_source_rgb(0.965, 0.945, 0.894);
  cr->rectangle(0, 0, width, H);
  cr->fill();

  // A few paper fibers, one fill so the sheet stays cheap to paint.
  cr->set_source_rgba(0.45, 0.36, 0.22, 0.05);
  for (int i = 0; i < 48; ++i) {
    const int x = static_cast<int>(fiber(i, 3) % static_cast<unsigned>(std::max(width, 1)));
    const int y = static_cast<int>(fiber(i, 9) % static_cast<unsigned>(std::max(static_cast<int>(H), 1)));
    cr->rectangle(x, y, 1 + static_cast<int>(fiber(i, 2) % 3), 1);
  }
  cr->fill();

  cr->set_source_rgba(0.62, 0.50, 0.32, 0.28);
  const double rule_limit = std::min(H, 4000.0);
  for (double y = 18; y < rule_limit; y += 22) {
    cr->move_to(8, y);
    cr->line_to(width - 6, y);
  }
  cr->set_line_width(0.6);
  cr->stroke();

  // Roll and perforation.
  cr->set_source_rgb(0.90, 0.86, 0.78);
  cr->rectangle(0, 0, width, 16);
  cr->fill();
  cr->set_source_rgb(0.55, 0.48, 0.40);
  for (int x = 14; x < width - 8; x += 14) {
    cr->arc(x, 14, 2.2, 0, 6.283);
    cr->fill();
  }
  cr->set_source_rgb(0.78, 0.22, 0.18);
  cr->set_line_width(1.4);
  cr->move_to(34, 22);
  cr->line_to(34, H);
  cr->stroke();

  auto layout = canvas_.create_pango_layout("");
  Pango::FontDescription head("DejaVu Sans");
  head.set_size(9 * PANGO_SCALE);
  head.set_weight(Pango::WEIGHT_BOLD);
  layout->set_font_description(head);
  layout->set_text("LUNDUKE");
  cr->set_source_rgb(0.35, 0.24, 0.16);
  cr->move_to(44, 22);
  layout->show_in_cairo_context(cr);
  Pango::FontDescription sub("DejaVu Sans");
  sub.set_size(8 * PANGO_SCALE);
  layout->set_font_description(sub);
  layout->set_text("CALCULATOR TAPE");
  cr->move_to(44, 36);
  layout->show_in_cairo_context(cr);
  cr->set_source_rgba(0.35, 0.24, 0.16, 0.45);
  cr->set_line_width(0.8);
  cr->move_to(44, 54);
  cr->line_to(width - 16, 54);
  cr->stroke();
  cr->move_to(44, 57);
  cr->line_to(width - 16, 57);
  cr->stroke();

  Pango::FontDescription mono("DejaVu Sans Mono");
  mono.set_size(11 * PANGO_SCALE);
  layout->set_font_description(mono);
  const int text_w = std::max(80, width - 56);
  layout->set_width(text_w * PANGO_SCALE);
  layout->set_wrap(Pango::WRAP_WORD_CHAR);

  if (!tape_ || tape_->lines.empty()) {
    cr->set_source_rgba(0.35, 0.28, 0.18, 0.55);
    layout->set_text("The tape is empty.\nType a line and press Enter.");
    cr->move_to(44, 68);
    layout->show_in_cairo_context(cr);
  }

  const bool fraction = settings_ && settings_->fraction;
  const int digits = settings_ ? settings_->digits : 20;
  for (const Row& row : rows_) {
    if (row.index < 0 || !tape_ || row.index >= static_cast<int>(tape_->lines.size())) continue;
    const TapeLine& line = tape_->lines[static_cast<std::size_t>(row.index)];
    if (row.index == hover_ || row.index == editing_) {
      cr->set_source_rgba(0.55, 0.42, 0.12, row.index == editing_ ? 0.16 : 0.08);
      cr->rectangle(4, row.y, width - 8, row.h);
      cr->fill();
    }
    cr->set_source_rgb(0.16, 0.13, 0.09);
    const std::string input = line.input;
    layout->set_text(input);
    cr->move_to(row.expr_x, row.expr_y);
    layout->show_in_cairo_context(cr);

    std::string shown;
    if (!line.error.empty()) {
      cr->set_source_rgb(0.55, 0.16, 0.13);
      shown = line.error;
    } else {
      cr->set_source_rgb(0.11, 0.16, 0.28);
      shown = line.result.format(fraction, digits);
    }
    layout->set_text(shown);
    cr->move_to(row.res_x, row.res_y);
    layout->show_in_cairo_context(cr);

    // Number underlines hint that a figure can be dragged.
    if (row.index == hover_) {
      cr->set_source_rgba(0.45, 0.28, 0.08, 0.35);
      cr->set_line_width(1);
      for (const NumHit& num : row.nums) {
        cr->move_to(num.x, row.expr_y + row.expr_h - 1);
        cr->line_to(num.x + num.w, row.expr_y + row.expr_h - 1);
      }
      cr->stroke();
    }
  }

  // Soft right-edge shade, like paper lifting off the desk.
  cr->set_source_rgba(0.35, 0.28, 0.16, 0.08);
  cr->rectangle(width - 8, 0, 8, H);
  cr->fill();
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
    if (event->y >= row.res_y - 2) press_result_ = true;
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
  signal_edit_line.emit(press_line_);
  return true;
}

}  // namespace lc

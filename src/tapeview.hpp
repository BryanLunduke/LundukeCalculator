// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 LCOS <lcos@lunduke.com>

#pragma once

#include "settings.hpp"
#include "tape.hpp"

#include <gtkmm/box.h>
#include <gtkmm/drawingarea.h>
#include <gtkmm/frame.h>
#include <gtkmm/scrolledwindow.h>

#include <string>
#include <vector>

namespace lc {

class TapeView : public Gtk::Frame {
 public:
  TapeView();
  void bind(Tape* tape, const Settings* settings);
  void set_editing(int index);
  void refresh();
  void restyle();
  void scroll_to_bottom();

  sigc::signal<void, int> signal_edit_line;
  sigc::signal<void, Glib::ustring> signal_copy;
  sigc::signal<void, int, Glib::ustring> signal_scrub;
  sigc::signal<void> signal_scrub_done;
  sigc::signal<void, int> signal_accept_suggestion;

 private:
  struct NumHit {
    int begin = 0;
    int end = 0;
    double x = 0;
    double w = 0;
  };
  struct Row {
    int index = -1;
    double y = 0;
    double h = 0;
    double expr_x = 0;
    double expr_y = 0;
    double expr_w = 0;
    double expr_h = 0;
    double res_x = 0;
    double res_y = 0;
    double res_w = 0;
    double res_h = 0;
    double hint_x = 0;
    double hint_y = 0;
    double hint_w = 0;
    double hint_h = 0;
    bool has_hint = false;
    std::string result_text;
    std::string result_head;
    std::string result_tail;
    bool negative = false;
    bool numeric = false;
    bool wrapped = false;
    std::vector<NumHit> nums;
  };

  bool on_draw_canvas(const Cairo::RefPtr<Cairo::Context>& cr);
  bool on_press(GdkEventButton* event);
  bool on_release(GdkEventButton* event);
  bool on_motion(GdkEventMotion* event);
  void layout_rows(int width);
  int row_at(double y) const;
  void ensure_layout();
  Glib::RefPtr<Pango::Layout> layout_;
  Pango::FontDescription mono_;
  Pango::FontDescription head_font_;
  bool fonts_ready_ = false;
  bool refreshing_ = false;
  int cached_digit_w_ = 8;
  int line_h_ = 12;
  int rule_pitch_ = 16;

  Gtk::Box body_{Gtk::ORIENTATION_VERTICAL};
  Gtk::DrawingArea slot_;
  Gtk::ScrolledWindow scroll_;
  Gtk::DrawingArea canvas_;
  Tape* tape_ = nullptr;
  const Settings* settings_ = nullptr;
  std::vector<Row> rows_;
  double content_h_ = 200;
  int requested_h_ = -1;
  int layout_width_ = 0;
  int editing_ = -1;
  int hover_ = -1;
  bool dragging_ = false;
  double press_x_ = 0;
  double press_y_ = 0;
  int press_line_ = -1;
  bool press_num_ = false;
  bool press_result_ = false;
  NumSpan scrub_span_{};
  std::string scrub_origin_;
};

}  // namespace lc

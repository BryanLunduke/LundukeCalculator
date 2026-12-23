// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 LCOS <lcos@lunduke.com>

#pragma once

#include <gtkmm/drawingarea.h>

#include <glibmm/ustring.h>
#include <sigc++/connection.h>

#include <cstdint>
#include <vector>

namespace lc {

// HP-style dot-matrix glass. Colors stay on the LCD; the bezel follows the theme.
class LcdView : public Gtk::DrawingArea {
 public:
  LcdView();
  ~LcdView() override;

  void set_focused(bool on);
  void set_cursor(int cursor);
  void set_selection(int lo, int hi);
  void set_flags(bool memory, bool busy, bool tape);
  void set_digits(int digits);
  void restyle();
  Glib::ustring result_text() const { return result_; }
  void show_state(const Glib::ustring& entry, int cursor, const Glib::ustring& result, bool error,
                  const Glib::ustring& angle, const Glib::ustring& base, const Glib::ustring& width,
                  bool focused, bool settled, int sel_lo = 0, int sel_hi = 0);

 protected:
  bool on_draw(const Cairo::RefPtr<Cairo::Context>& cr) override;

 private:
  bool on_blink();
  void note_activity(const Glib::ustring& entry, int cursor);
  void describe();
  void ensure_blink();
  void cache_codes();
  void begin_settle();

  Glib::ustring entry_;
  std::vector<unsigned> entry_codes_;
  int cursor_ = 0;
  int sel_lo_ = 0;
  int sel_hi_ = 0;
  Glib::ustring result_;
  std::vector<unsigned> result_codes_;
  bool error_ = false;
  bool settled_ = false;
  Glib::ustring angle_ = "DEG";
  Glib::ustring base_;
  Glib::ustring width_;
  bool focused_ = false;
  bool blink_on_ = true;
  bool idle_ = false;
  bool memory_ = false;
  bool busy_ = false;
  bool tape_ = false;
  bool settling_ = false;
  int digits_ = 20;
  std::int64_t active_us_ = 0;
  std::int64_t last_change_us_ = 0;
  sigc::connection blink_;
  sigc::connection settle_;
  int cursor_x_ = 0;
  int cursor_y_ = 0;
  int cursor_w_ = 1;
  int cursor_h_ = 1;
  bool have_cursor_ = false;
};

}  // namespace lc

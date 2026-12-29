// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 LCOS <lcos@lunduke.com>

#pragma once

#include "eval.hpp"
#include "facepanel.hpp"
#include "keypad.hpp"
#include "lcd.hpp"
#include "pagelayout.hpp"
#include "progface.hpp"
#include "progrpn.hpp"
#include "rpn.hpp"
#include "settings.hpp"
#include "tape.hpp"
#include "tapeview.hpp"
#include "theme.hpp"
#include "tools.hpp"
#include "worker.hpp"

#include <gtkmm/menuitem.h>
#include <gtkmm/notebook.h>
#include <gtkmm/spinner.h>

#include <gtkmm/box.h>
#include <gtkmm/checkbutton.h>
#include <gtkmm/checkmenuitem.h>
#include <gtkmm/entry.h>
#include <gtkmm/overlay.h>
#include <gtkmm/frame.h>
#include <gtkmm/grid.h>
#include <gtkmm/label.h>
#include <gtkmm/menubar.h>
#include <gtkmm/paned.h>
#include <gtkmm/radiobutton.h>
#include <gtkmm/radiomenuitem.h>
#include <gtkmm/separatormenuitem.h>
#include <gtkmm/scrolledwindow.h>
#include <gtkmm/stack.h>
#include <gtkmm/statusbar.h>
#include <gtkmm/printcontext.h>
#include <gtkmm/window.h>

#include <sigc++/connection.h>

#include <cstdint>
#include <deque>
#include <memory>
#include <string>
#include <vector>

namespace lc {

struct TapeDoc {
  std::string title = "Tape";
  std::string path;
  Tape tape;
  std::vector<TapeMemento> undo;
  std::vector<TapeMemento> redo;
  // Live RPN machine for this tab. Restored on switch, close, and relaunch.
  RpnSnapshot rpn;
  bool have_rpn = false;
  ProgRpnSnapshot prpn;
  bool have_prpn = false;
  // Algebraic MS/MR/M+/MC for this tab. Isolated from every other tape.
  Value memory = Value::rational(0);
  bool memory_set = false;
  // RPN stack history for this tab, kept in step with the tape snapshots.
  std::vector<RpnSnapshot> rpn_undo;
  std::vector<RpnSnapshot> rpn_redo;
  std::vector<TapeMemento> rpn_tape_undo;
  std::vector<TapeMemento> rpn_tape_redo;
  std::vector<ProgRpnSnapshot> prpn_undo;
  std::vector<ProgRpnSnapshot> prpn_redo;
  std::vector<TapeMemento> prpn_tape_undo;
  std::vector<TapeMemento> prpn_tape_redo;
};

class MainWindow : public Gtk::Window {
 public:
  MainWindow(gint64 started_us, bool self_test);
  ~MainWindow() override;
  bool export_pdf(const std::string& path);
  void refit();
  bool check_layout(std::string& why);

 protected:
  bool on_key_press_event(GdkEventKey* event) override;
  bool on_configure_event(GdkEventConfigure* event) override;
  double startup_ms() const { return startup_ms_; }

 private:
  void build_menu();
  void build_menu_shell();
  bool menus_ready_ = false;
  void stop_calc();
  void rebuild_tapes_menu();
  void ensure_tools();
  void open_tool(const std::string& name);
  void set_prog_base(int base);
  void rewrite_entry_base(int old_base, int new_base);
  void set_prog_width(int bits);
  void set_prog_signed(bool on);
  void sync_tools();
  Value active_result() const;
  void stamp_line_mode(TapeLine& line);
  void wire();
  void load_session();
  void save_state();
  bool save_tape();
  bool save_all_tapes();
  void attach_loaded_tapes();
  void dump_session() const;
  void recalc();
  void recalc_from(int index);
  void submit_calc(int edited);
  void on_calc_done();
  void show_busy(bool on);
  void accept_suggestion(int index);
  void new_tape_tab();
  void close_tape_tab();
  void switch_doc(int index);
  void reparent_tape();
  void reset_draft();
  void stash_rpn();
  void load_rpn();
  void stash_prpn();
  void load_prpn();
  void set_tape_tab_title(const std::string& title);
  void show_active_tape();
  void remember_recent(const std::string& path);
  void rebuild_recent_menu();
  int find_open_path(const std::string& path) const;
  bool open_tape_path(const std::string& path, bool cli);
  void wait_for_eval();
  std::string copy_text_for(const Value& value) const;
  Tape& tape() { return docs_[static_cast<std::size_t>(active_doc_)].tape; }
  const Tape& tape() const { return docs_[static_cast<std::size_t>(active_doc_)].tape; }
  TapeDoc& doc() { return docs_[static_cast<std::size_t>(active_doc_)]; }
  const TapeDoc& doc() const { return docs_[static_cast<std::size_t>(active_doc_)]; }
  Options preview_options() const;
  void note_rpn_history();
  void undo_rpn();
  void redo_rpn();
  void ensure_pad(int face);
  bool in_rpn() const { return settings_.faceplate == mode_index(Mode::Rpn); }
  bool in_prog_rpn() const { return settings_.faceplate == mode_index(Mode::ProgrammerRpn); }
  bool in_stack() const { return in_rpn() || in_prog_rpn(); }
  bool in_prog_face() const { return programmer_face(settings_.faceplate); }
  bool active_memory_set() const {
    if (in_rpn()) return rpn_.memory_set();
    if (in_prog_rpn()) return prpn_.memory_set();
    if (docs_.empty() || active_doc_ < 0 || active_doc_ >= static_cast<int>(docs_.size())) return false;
    return docs_[static_cast<std::size_t>(active_doc_)].memory_set;
  }
  void apply_rpn_settings();
  void refresh_rpn();
  void log_rpn(const std::string& text);
  bool handle_rpn_key(GdkEventKey* event);
  void rpn_command(const std::string& action);
  void apply_prpn_settings();
  void refresh_prpn();
  void log_prpn(const std::string& text);
  void note_prpn_history();
  void undo_prpn();
  void redo_prpn();
  bool handle_prpn_key(GdkEventKey* event);
  void prpn_command(const std::string& action);
  void set_rpn_unlimited(bool on);
  void set_rpn_format(int format);
  void ensure_programmer();
  bool handle_paste();
  void paste_clipboard();
  static void paste_thunk(GtkEntry* entry, gpointer data);
  void offer_column_paste(const std::vector<std::string>& numbers);
  void show_whats_new();
  void refresh_preview();
  void refresh_status();
  void push_lcd(const std::string& result, bool error, bool show_result);
  void sync_mode_menu();
  void set_face(int face);
  void set_theme_choice(int theme);
  void apply_theme();
  void set_show_tape(bool on);
  void apply_tape_visibility();
  void resize_for_tape(bool on);
  int tape_span() const;
  bool monitor_workarea(int& x, int& y, int& w, int& h);
  void frame_insets(int& left, int& right, int& top, int& bottom) const;
  void clamp_to_workarea(int& w, int& h, bool reposition);
  void fit_frame_to_workarea();
  void arm_frame_clamp();
  void settle_tape_resize(bool force);
  void sync_lcd_caret();
  void fit_paned();
  void relayout_bits();
  void update_programmer(const Value& value);
  void insert_text(const Glib::ustring& text);
  void keep_entry_caret();
  std::string lcd_format(const Value& value) const;
  void apply_power_key(const std::string& suffix);
  bool continue_from_ans();
  bool continue_operator_key(guint keyval);
  void continue_typed_ans();
  void commit_entry();
  bool repeat_last_operation();
  void sync_min_size();
  void begin_edit(int index);
  void cancel_edit();
  void on_action(const Glib::ustring& action);
  void toggle_bit(int bit);
  void set_status(const Glib::ustring& text);
  void show_preferences();
  void show_about();
  void show_examples();
  void show_shortcuts();
  void clear_tape();
  void open_tape();
  void save_tape_as();
  void print_tape();
  void draw_tape_page(const Glib::RefPtr<Gtk::PrintContext>& ctx, int page, const PagePlan& plan);
  Options current_options() const;
  Environment env_before(int index) const;
  void copy_result_or_selection();
  void push_undo();
  void undo_tape();
  void redo_tape();
  void restore_tape(const TapeMemento& memento);
  TapeMemento capture_tape() const;
  void update_history_menu();

  gint64 started_us_ = 0;
  bool self_test_ = false;
  bool reported_ = false;
  double startup_ms_ = 0;
  bool updating_ = false;
  int editing_ = -1;
  std::string edit_original_;
  int edit_base_ = 10;
  bool edit_programmer_ = false;
  int edit_word_bits_ = 64;
  bool edit_word_signed_ = false;
  bool edit_rpn_ = false;
  LineKind edit_kind_ = LineKind::Expr;
  Value edit_result_;
  std::string edit_error_;
  Value preview_;
  bool continue_ans_ = false;

  Settings settings_;
  Engine engine_;
  std::deque<TapeDoc> docs_;
  int active_doc_ = 0;
  // Keep the live RPN machine with the tape documents so a notebook teardown
  // during destruction cannot snapshot a machine that has already gone away.
  RpnEngine rpn_;
  ProgRpnEngine prpn_;
  CalcWorker worker_;
  bool destroying_ = false;
  sigc::connection switch_page_conn_;
  sigc::connection busy_timeout_conn_;
  sigc::connection tape_resize_conn_;
  sigc::connection tape_settle_conn_;
  sigc::connection frame_clamp_conn_;
  sigc::connection popup_timeout_conn_;
  std::string pending_open_path_;
  std::uint64_t generation_ = 0;
  bool busy_ = false;
  bool calc_pending_ = false;

  Glib::RefPtr<Gtk::AccelGroup> accel_;
  Gtk::Box root_{Gtk::ORIENTATION_VERTICAL};
  Gtk::MenuBar menu_;
  Gtk::Spinner spinner_;
  Gtk::Paned paned_{Gtk::ORIENTATION_HORIZONTAL};
  Gtk::Notebook notebook_;
  std::vector<Gtk::Box*> tape_pages_;
  TapeView tape_view_;
  FacePanel right_;
  int layout_width_ = 0;
  bool tape_animating_ = false;
  bool paned_dragging_ = false;
  bool await_frame_clamp_ = false;
  int frame_clamp_tries_ = 0;
  int paned_seen_width_ = 0;
  int tape_goal_w_ = 0;
  // -1: tape was already open at launch. >=0: pixels added when the tape opened.
  int tape_open_span_ = -1;
  int tape_closed_w_ = 0;
  int tape_open_w_ = 0;
  Gtk::Overlay display_;
  LcdView lcd_;
  bool entry_truncated_ = false;
  Gtk::Entry entry_;
  std::unique_ptr<ProgFace> prog_;
  Gtk::Box keypad_row_{Gtk::ORIENTATION_HORIZONTAL, 4};
  Gtk::Stack stack_;
  std::unique_ptr<Keypad> basic_pad_;
  std::unique_ptr<Keypad> sci_pad_;
  std::unique_ptr<Keypad> prog_pad_;
  std::unique_ptr<Keypad> rpn_pad_;
  std::unique_ptr<Keypad> prpn_pad_;
  std::unique_ptr<FloatWindow> float_win_;
  std::unique_ptr<AsciiWindow> ascii_win_;
  std::unique_ptr<FieldWindow> field_win_;
  Gtk::Frame status_frame_;
  Gtk::Label status_;
  std::string save_error_;

  Gtk::RadioMenuItem* mi_basic_ = nullptr;
  Gtk::RadioMenuItem* mi_sci_ = nullptr;
  Gtk::RadioMenuItem* mi_prog_ = nullptr;
  Gtk::RadioMenuItem* mi_rpn_ = nullptr;
  Gtk::RadioMenuItem* mi_prpn_ = nullptr;
  Gtk::CheckMenuItem* mi_rpn_unl_ = nullptr;
  Gtk::RadioMenuItem* mi_rpn_norm_ = nullptr;
  Gtk::RadioMenuItem* mi_rpn_fix_ = nullptr;
  Gtk::RadioMenuItem* mi_rpn_sci_ = nullptr;
  Gtk::RadioMenuItem* mi_rpn_eng_ = nullptr;
  Gtk::SeparatorMenuItem* mode_rpn_sep_ = nullptr;
  Gtk::RadioMenuItem* mi_hex_ = nullptr;
  Gtk::RadioMenuItem* mi_dec_ = nullptr;
  Gtk::RadioMenuItem* mi_oct_ = nullptr;
  Gtk::RadioMenuItem* mi_bin_ = nullptr;
  Gtk::RadioMenuItem* mi_byte_ = nullptr;
  Gtk::RadioMenuItem* mi_word_ = nullptr;
  Gtk::RadioMenuItem* mi_dword_ = nullptr;
  Gtk::RadioMenuItem* mi_qword_ = nullptr;
  Gtk::RadioMenuItem* mi_unsigned_ = nullptr;
  Gtk::RadioMenuItem* mi_signed_ = nullptr;
  Gtk::SeparatorMenuItem* mode_sign_sep_ = nullptr;
  Gtk::SeparatorMenuItem* mode_base_sep_ = nullptr;
  Gtk::SeparatorMenuItem* mode_width_sep_ = nullptr;
  Gtk::MenuItem* mi_float_ = nullptr;
  Gtk::MenuItem* mi_ascii_ = nullptr;
  Gtk::MenuItem* mi_fields_ = nullptr;
  Gtk::CheckMenuItem* mi_fraction_ = nullptr;
  Gtk::CheckMenuItem* mi_degrees_ = nullptr;
  Gtk::CheckMenuItem* mi_tape_ = nullptr;
  Gtk::RadioMenuItem* mi_theme_classic_ = nullptr;
  Gtk::RadioMenuItem* mi_theme_braun_ = nullptr;
  Gtk::RadioMenuItem* mi_theme_amber_ = nullptr;
  Gtk::MenuItem* mi_stop_ = nullptr;
  Gtk::Menu* view_menu_ = nullptr;
  Gtk::MenuItem* view_item_ = nullptr;
  Gtk::Menu* mode_menu_ = nullptr;
  Gtk::MenuItem* mode_item_ = nullptr;
  Gtk::MenuItem* tools_item_ = nullptr;
  Gtk::Menu* tapes_menu_ = nullptr;
  Gtk::MenuItem* mi_undo_ = nullptr;
  Gtk::MenuItem* mi_redo_ = nullptr;
  Gtk::Menu* recent_menu_ = nullptr;
  bool history_lock_ = false;
  bool edit_saved_ = false;
  bool scrub_saved_ = false;
};

}  // namespace lc

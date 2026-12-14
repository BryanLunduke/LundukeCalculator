// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 LCOS <lcos@lunduke.com>

#pragma once

#include "eval.hpp"
#include "keypad.hpp"
#include "pagelayout.hpp"
#include "pretty.hpp"
#include "settings.hpp"
#include "tape.hpp"
#include "tapeview.hpp"
#include "tools.hpp"
#include "worker.hpp"

#include <gtkmm/menuitem.h>
#include <gtkmm/notebook.h>
#include <gtkmm/spinner.h>
#include <gtkmm/toolbutton.h>

#include <gtkmm/box.h>
#include <gtkmm/checkbutton.h>
#include <gtkmm/checkmenuitem.h>
#include <gtkmm/entry.h>
#include <gtkmm/frame.h>
#include <gtkmm/grid.h>
#include <gtkmm/label.h>
#include <gtkmm/menubar.h>
#include <gtkmm/paned.h>
#include <gtkmm/radiobutton.h>
#include <gtkmm/radiomenuitem.h>
#include <gtkmm/scrolledwindow.h>
#include <gtkmm/radiotoolbutton.h>
#include <gtkmm/stack.h>
#include <gtkmm/statusbar.h>
#include <gtkmm/toggletoolbutton.h>
#include <gtkmm/toolbar.h>
#include <gtkmm/printcontext.h>
#include <gtkmm/window.h>

#include <cstdint>
#include <deque>
#include <memory>
#include <string>
#include <vector>

namespace lc {

struct TapeMemento {
  std::vector<std::string> lines;
};

struct TapeDoc {
  std::string title = "Tape";
  std::string path;
  Tape tape;
};

class MainWindow : public Gtk::Window {
 public:
  MainWindow(gint64 started_us, bool self_test);
  void export_pdf(const std::string& path);
  void refit();
  bool check_layout(std::string& why);
  double startup_ms() const { return startup_ms_; }

 private:
  void build_menu();
  void build_menu_shell();
  bool menus_ready_ = false;
  void build_toolbar();
  void build_programmer();
  void wire();
  void load_session();
  void save_state();
  void save_tape();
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
  void remember_recent(const std::string& path);
  void rebuild_recent_menu();
  Tape& tape() { return docs_[static_cast<std::size_t>(active_doc_)].tape; }
  const Tape& tape() const { return docs_[static_cast<std::size_t>(active_doc_)].tape; }
  void ensure_pad(int face);
  void ensure_programmer();
  bool handle_paste();
  static void paste_thunk(GtkEntry* entry, gpointer data);
  void offer_column_paste(const std::vector<std::string>& numbers);
  void show_whats_new();
  void refresh_preview();
  void refresh_status();
  void set_face(int face);
  void fit_paned();
  void relayout_bits();
  void update_programmer(const Value& value);
  void insert_text(const Glib::ustring& text);
  void commit_entry();
  void begin_edit(int index);
  void cancel_edit();
  void on_action(const Glib::ustring& action);
  void toggle_bit(int bit);
  void set_status(const Glib::ustring& text);
  void show_preferences();
  void show_about();
  void show_examples();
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
  Value preview_;
  Value memory_ = Value::rational(0);
  bool memory_set_ = false;

  Settings settings_;
  Engine engine_;
  std::deque<TapeDoc> docs_;
  int active_doc_ = 0;
  CalcWorker worker_;
  std::uint64_t generation_ = 0;
  bool busy_ = false;
  bool calc_pending_ = false;
  bool tools_ready_ = false;

  Glib::RefPtr<Gtk::AccelGroup> accel_;
  Gtk::Box root_{Gtk::ORIENTATION_VERTICAL};
  Gtk::MenuBar menu_;
  Gtk::Toolbar toolbar_;
  Gtk::ToolButton stop_btn_{"Stop"};
  Gtk::Spinner spinner_;
  Gtk::RadioToolButton basic_btn_{"Basic"};
  Gtk::RadioToolButton sci_btn_{"Scientific"};
  Gtk::RadioToolButton prog_btn_{"Programmer"};
  Gtk::ToggleToolButton frac_btn_{"Decimal"};
  Gtk::ToggleToolButton deg_btn_{"Degrees"};
  Gtk::Paned paned_{Gtk::ORIENTATION_HORIZONTAL};
  Gtk::Notebook notebook_;
  std::vector<Gtk::Box*> tape_pages_;
  TapeView tape_view_;
  Gtk::Box right_{Gtk::ORIENTATION_VERTICAL};
  Gtk::ScrolledWindow pretty_scroll_;
  PrettyView pretty_;
  bool entry_truncated_ = false;
  Gtk::Entry entry_;
  Gtk::Box prog_box_{Gtk::ORIENTATION_VERTICAL, 4};
  Gtk::Box base_row_{Gtk::ORIENTATION_HORIZONTAL, 6};
  Gtk::Box width_row_{Gtk::ORIENTATION_HORIZONTAL, 6};
  Gtk::Label hex_{"HEX"};
  Gtk::Label dec_{"DEC"};
  Gtk::Label oct_{"OCT"};
  Gtk::Label bin_{"BIN"};
  Gtk::RadioButton base_hex_{"Hex"};
  Gtk::RadioButton base_dec_{"Dec"};
  Gtk::RadioButton base_oct_{"Oct"};
  Gtk::RadioButton base_bin_{"Bin"};
  Gtk::RadioButton bits8_{"8"};
  Gtk::RadioButton bits16_{"16"};
  Gtk::RadioButton bits32_{"32"};
  Gtk::RadioButton bits64_{"64"};
  Gtk::CheckButton signed_btn_{"Signed"};
  Gtk::Grid bit_grid_;
  std::vector<Gtk::Button*> bit_btns_;
  Gtk::Stack stack_;
  std::unique_ptr<Keypad> basic_pad_;
  std::unique_ptr<Keypad> sci_pad_;
  std::unique_ptr<Keypad> prog_pad_;
  std::unique_ptr<SideTools> tools_;
  Gtk::Frame status_frame_;
  Gtk::Label status_;

  Gtk::RadioMenuItem* mi_basic_ = nullptr;
  Gtk::RadioMenuItem* mi_sci_ = nullptr;
  Gtk::RadioMenuItem* mi_prog_ = nullptr;
  Gtk::CheckMenuItem* mi_toolbar_ = nullptr;
  Gtk::CheckMenuItem* mi_fraction_ = nullptr;
  Gtk::MenuItem* mi_undo_ = nullptr;
  Gtk::MenuItem* mi_redo_ = nullptr;
  Gtk::Menu* recent_menu_ = nullptr;
  std::vector<TapeMemento> undo_;
  std::vector<TapeMemento> redo_;
  bool history_lock_ = false;
  bool edit_saved_ = false;
  bool scrub_saved_ = false;
};

}  // namespace lc

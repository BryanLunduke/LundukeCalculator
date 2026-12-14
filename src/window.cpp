// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 LCOS <lcos@lunduke.com>

#include "window.hpp"

#include "pagelayout.hpp"
#include "parse.hpp"
#include "paste.hpp"
#include "text.hpp"
#include "version.hpp"

#include <glibmm/miscutils.h>

#include <gdkmm/pixbuf.h>
#include <glib.h>

#include <gtkmm/filefilter.h>

#include <gdk/gdkkeysyms.h>
#include <glibmm/fileutils.h>
#include <glibmm/main.h>
#include <gtkmm/aboutdialog.h>
#include <gtkmm/dialog.h>
#include <gtkmm/filechooserdialog.h>
#include <gtkmm/main.h>
#include <gtkmm/messagedialog.h>
#include <gtkmm/printoperation.h>
#include <gtkmm/radiomenuitem.h>
#include <gtkmm/scrolledwindow.h>
#include <gtkmm/separatormenuitem.h>
#include <gtkmm/separatortoolitem.h>
#include <gtkmm/spinbutton.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <iostream>
#include <sstream>
#include <unistd.h>
#include <vector>

namespace lc {

namespace {

std::string wrap_bin_groups(const std::string& grouped) {
  std::vector<std::string> groups;
  std::string cur;
  for (char c : grouped) {
    if (c == ' ') {
      if (!cur.empty()) groups.push_back(cur);
      cur.clear();
    } else {
      cur.push_back(c);
    }
  }
  if (!cur.empty()) groups.push_back(cur);
  std::string out;
  for (std::size_t i = 0; i < groups.size(); ++i) {
    if (i > 0) out.push_back(i % 8 == 0 ? '\n' : ' ');
    out += groups[i];
  }
  return out;
}

const char* kExamples[][2] = {
    {"0.1 + 0.2", "Exact decimal, not binary dust"},
    {"1/3 + 1/6", "Stays the fraction 1/2"},
    {"2^1000", "A 302-digit integer"},
    {"sqrt(1/2) + 2^10", "Roots and superscripts as you type"},
    {"5 ft 11 in in cm", "Feet and inches, then centimetres"},
    {"350 mi / 11 gal in mpg", "Fuel economy"},
    {"100 km/h in mph", "Speed"},
    {"2 GiB in MB", "Binary and decimal data sizes"},
    {"32 F in C", "Temperature"},
    {"Dec 25 - today", "Days until that date"},
    {"3h 40m + 2h 35m", "Hours and minutes"},
    {"15% of 84.20", "Percent of an amount"},
    {"84.20 + 15%", "Add a percent"},
    {"rent = 1450", "Name a line, then use it"},
    {"sin(30)", "Exact in degree mode"},
    {"0xFF AND 0x0F", "Programmer logic"},
    {"20% off 80", "A natural phrase"},
    {"15 is what % of 60", "What percent"},
    {"tip 18% on 64.20 split 3", "Tip, then split the total"},
    {"# Groceries", "A heading. sum above stops here"},
    {"sum above", "Total since the last heading or blank line"},
    {"1 cup flour in g", "A cooking density"},
    {"30 mpg in L/100km", "Fuel economy, reciprocal units"},
};

}  // namespace

MainWindow::MainWindow(gint64 started_us, bool self_test)
    : started_us_(started_us), self_test_(self_test) {
  if (std::getenv("LUNDUKE_CALC_TIMING")) {
    std::cerr << "ctor_ms=" << (g_get_monotonic_time() - started_us_) / 1000.0 << "\n";
  }
  docs_.push_back(TapeDoc{});
  set_title(LC_APP_NAME);
  set_default_icon_name(LC_APP_ID);
  accel_ = Gtk::AccelGroup::create();
  add_accel_group(accel_);
  worker_.dispatcher().connect([this] { on_calc_done(); });

  load_session();
  if (std::getenv("LUNDUKE_CALC_TIMING")) {
    std::cerr << "after_session_ms=" << (g_get_monotonic_time() - started_us_) / 1000.0 << "\n";
  }
  if (const char* geom = std::getenv("LUNDUKE_CALC_GEOMETRY")) {
    int w = 800;
    int h = 600;
    if (std::sscanf(geom, "%dx%d", &w, &h) == 2) {
      settings_.width = w;
      settings_.height = h;
    }
  }
  set_default_size(settings_.width, settings_.height);
  set_size_request(640, 480);

  build_menu_shell();
  if (std::getenv("LUNDUKE_CALC_TIMING")) std::cerr << "after_menu_ms=" << (g_get_monotonic_time() - started_us_) / 1000.0 << "\n";
  build_toolbar();
  if (std::getenv("LUNDUKE_CALC_TIMING")) std::cerr << "after_toolbar_ms=" << (g_get_monotonic_time() - started_us_) / 1000.0 << "\n";

  entry_.set_placeholder_text("Type a calculation and press Enter");
  entry_.get_style_context()->add_class("calc-entry");
  entry_.set_width_chars(10);
  entry_.set_hexpand(true);
  entry_.set_margin_start(6);
  entry_.set_margin_end(6);
  entry_.set_margin_bottom(2);
  pretty_.set_margin_start(6);
  pretty_.set_margin_end(6);
  pretty_.set_margin_top(6);
  pretty_scroll_.set_policy(Gtk::POLICY_AUTOMATIC, Gtk::POLICY_AUTOMATIC);
  pretty_scroll_.set_shadow_type(Gtk::SHADOW_IN);
  pretty_scroll_.set_propagate_natural_width(false);
  pretty_scroll_.set_propagate_natural_height(false);
  pretty_scroll_.set_size_request(-1, 140);
  pretty_scroll_.add(pretty_);

  ensure_pad(0);
  if (std::getenv("LUNDUKE_CALC_TIMING")) std::cerr << "after_pad_ms=" << (g_get_monotonic_time() - started_us_) / 1000.0 << "\n";
  stack_.set_hexpand(true);
  stack_.set_vexpand(true);
  stack_.set_hhomogeneous(false);
  stack_.set_vhomogeneous(false);

  prog_box_.set_no_show_all(true);
  prog_box_.set_margin_start(6);
  prog_box_.set_margin_end(6);
  right_.pack_start(pretty_scroll_, Gtk::PACK_SHRINK);
  right_.pack_start(entry_, Gtk::PACK_SHRINK);
  right_.pack_start(prog_box_, Gtk::PACK_SHRINK);
  right_.pack_start(stack_, Gtk::PACK_EXPAND_WIDGET);
  right_.set_hexpand(true);

  auto* first_page = Gtk::manage(new Gtk::Box(Gtk::ORIENTATION_VERTICAL));
  first_page->pack_start(tape_view_, Gtk::PACK_EXPAND_WIDGET);
  tape_pages_.push_back(first_page);
  notebook_.append_page(*first_page, docs_[0].title);
  notebook_.signal_switch_page().connect([this](Gtk::Widget*, guint page) {
    if (updating_) return;
    switch_doc(static_cast<int>(page));
  });
  paned_.pack1(notebook_, true, true);
  paned_.pack2(right_, true, true);
  paned_.set_position(settings_.paned);
  paned_.set_wide_handle(false);

  status_.set_xalign(0);
  spinner_.set_no_show_all(true);
  spinner_.set_margin_end(6);
  status_.set_margin_start(6);
  status_.set_margin_end(6);
  status_.set_margin_top(2);
  status_.set_margin_bottom(2);
  auto* status_row = Gtk::manage(new Gtk::Box(Gtk::ORIENTATION_HORIZONTAL, 4));
  status_row->pack_start(spinner_, Gtk::PACK_SHRINK);
  status_row->pack_start(status_, Gtk::PACK_EXPAND_WIDGET);
  status_frame_.add(*status_row);
  status_frame_.set_shadow_type(Gtk::SHADOW_IN);

  root_.pack_start(menu_, Gtk::PACK_SHRINK);
  root_.pack_start(toolbar_, Gtk::PACK_SHRINK);
  root_.pack_start(paned_, Gtk::PACK_EXPAND_WIDGET);
  root_.pack_start(status_frame_, Gtk::PACK_SHRINK);
  add(root_);

  tape_view_.bind(&tape(), &settings_);
  wire();
  if (settings_.faceplate == 0) set_face(0);
  tape_view_.refresh();

  signal_map().connect_notify([this] {
    if (std::getenv("LUNDUKE_CALC_TIMING")) {
      std::cerr << "map_enter_ms=" << (g_get_monotonic_time() - started_us_) / 1000.0 << "\n";
    }
    resize(settings_.width, settings_.height);
    move(0, 0);
    fit_paned();
    if (!settings_.show_toolbar) toolbar_.hide();
    if (settings_.faceplate != 0) set_face(settings_.faceplate);
    if (const char* tool = std::getenv("LUNDUKE_CALC_TOOL")) {
      if (tools_) tools_->select_page(tool);
    }
    entry_.grab_focus();
    if (!reported_) {
      reported_ = true;
      startup_ms_ = (g_get_monotonic_time() - started_us_) / 1000.0;
      if (self_test_ || std::getenv("LUNDUKE_CALC_TIMING")) {
        std::cerr << "startup_ms=" << startup_ms_ << "\n";
      }
    }
    tape_view_.scroll_to_bottom();
    Glib::signal_idle().connect_once([this] {
      build_menu();
      if (const char* extra = std::getenv("LUNDUKE_CALC_TAPE2")) {
        try {
          new_tape_tab();
          tape().deserialize(Glib::file_get_contents(extra));
          recalc();
        } catch (const Glib::Error&) {
        }
      }
      if (std::getenv("LUNDUKE_CALC_PASTE_PROMPT")) {
        offer_column_paste({"12.50", "4.25", "18.00"});
      }
      if (const char* typed = std::getenv("LUNDUKE_CALC_COMMIT")) {
        if (entry_.get_text().empty()) entry_.set_text(typed);
        commit_entry();
      } else {
        submit_calc(-1);
      }
    });
  });
  signal_delete_event().connect([this](GdkEventAny*) {
    save_state();
    return false;
  });

  if (const char* face = std::getenv("LUNDUKE_CALC_FACE")) {
    if (std::string(face) == "scientific") set_face(1);
    else if (std::string(face) == "programmer") set_face(2);
    else set_face(0);
  }
  if (const char* typed = std::getenv("LUNDUKE_CALC_ENTRY")) {
    entry_.set_text(typed);
  }
  if (std::getenv("LUNDUKE_CALC_TIMING")) {
    std::cerr << "after_window_ms=" << (g_get_monotonic_time() - started_us_) / 1000.0 << "\n";
  }
}

void MainWindow::build_menu_shell() {
  const char* names[] = {"_File", "_Edit", "_View", "_Mode", "_Help"};
  for (const char* name : names) {
    auto* item = Gtk::manage(new Gtk::MenuItem(name, true));
    item->set_submenu(*Gtk::manage(new Gtk::Menu()));
    menu_.append(*item);
  }
}

void MainWindow::build_menu() {
  if (menus_ready_) return;
  menus_ready_ = true;
  for (Gtk::Widget* child : menu_.get_children()) menu_.remove(*child);
  auto item = [&](const char* label, const sigc::slot<void>& slot, guint key = 0) {
    auto* menu_item = Gtk::manage(new Gtk::MenuItem(label, true));
    menu_item->signal_activate().connect(slot);
    if (key != 0) {
      menu_item->add_accelerator("activate", accel_, key, Gdk::CONTROL_MASK, Gtk::ACCEL_VISIBLE);
    }
    return menu_item;
  };

  auto* file_menu = Gtk::manage(new Gtk::Menu());
  file_menu->append(*item("_New Tape", [this] { new_tape_tab(); }, GDK_KEY_n));
  file_menu->append(*item("_Open…", [this] { open_tape(); }, GDK_KEY_o));
  file_menu->append(*item("_Save", [this] { save_tape(); set_status("Tape saved"); }, GDK_KEY_s));
  file_menu->append(*item("Save _As…", [this] { save_tape_as(); }));
  file_menu->append(*item("_Close Tape", [this] { close_tape_tab(); }, GDK_KEY_w));
  recent_menu_ = Gtk::manage(new Gtk::Menu());
  auto* recent_item = Gtk::manage(new Gtk::MenuItem("_Recent", true));
  recent_item->set_submenu(*recent_menu_);
  file_menu->append(*recent_item);
  rebuild_recent_menu();
  file_menu->append(*Gtk::manage(new Gtk::SeparatorMenuItem()));
  file_menu->append(*item("_Print…", [this] { print_tape(); }, GDK_KEY_p));
  file_menu->append(*Gtk::manage(new Gtk::SeparatorMenuItem()));
  file_menu->append(*item("_Quit", [this] { save_state(); hide(); }, GDK_KEY_q));
  auto* file = Gtk::manage(new Gtk::MenuItem("_File", true));
  file->set_submenu(*file_menu);

  auto* edit_menu = Gtk::manage(new Gtk::Menu());
  edit_menu->append(*item("_Copy Result", [this] { copy_result_or_selection(); }, GDK_KEY_c));
  mi_undo_ = Gtk::manage(new Gtk::MenuItem("_Undo", true));
  mi_undo_->signal_activate().connect([this] { undo_tape(); });
  mi_undo_->add_accelerator("activate", accel_, GDK_KEY_z, Gdk::CONTROL_MASK, Gtk::ACCEL_VISIBLE);
  edit_menu->append(*mi_undo_);
  mi_redo_ = Gtk::manage(new Gtk::MenuItem("_Redo", true));
  mi_redo_->signal_activate().connect([this] { redo_tape(); });
  mi_redo_->add_accelerator("activate", accel_, GDK_KEY_z, Gdk::CONTROL_MASK | Gdk::SHIFT_MASK,
                            Gtk::ACCEL_VISIBLE);
  mi_redo_->add_accelerator("activate", accel_, GDK_KEY_y, Gdk::CONTROL_MASK, Gtk::ACCEL_VISIBLE);
  edit_menu->append(*mi_redo_);
  update_history_menu();
  edit_menu->append(*item("_Paste", [this] { handle_paste(); }, GDK_KEY_v));
  edit_menu->append(*item("Clear _Tape", [this] { clear_tape(); }));
  edit_menu->append(*item("Clear _Entry", [this] { cancel_edit(); entry_.set_text(""); }));
  edit_menu->append(*item("_Delete Last Line", [this] {
    if (!tape().lines.empty()) {
      push_undo();
      tape().remove_line(static_cast<int>(tape().lines.size()) - 1);
      recalc();
      save_tape();
    }
  }));
  edit_menu->append(*Gtk::manage(new Gtk::SeparatorMenuItem()));
  edit_menu->append(*item("P_references…", [this] { show_preferences(); }));
  auto* edit = Gtk::manage(new Gtk::MenuItem("_Edit", true));
  edit->set_submenu(*edit_menu);

  auto* view_menu = Gtk::manage(new Gtk::Menu());
  mi_toolbar_ = Gtk::manage(new Gtk::CheckMenuItem("Show _Toolbar", true));
  mi_toolbar_->set_active(settings_.show_toolbar);
  mi_toolbar_->signal_toggled().connect([this] {
    if (updating_) return;
    settings_.show_toolbar = mi_toolbar_->get_active();
    if (settings_.show_toolbar) toolbar_.show();
    else toolbar_.hide();
  });
  mi_fraction_ = Gtk::manage(new Gtk::CheckMenuItem("Show _Fractions", true));
  mi_fraction_->set_active(settings_.fraction);
  mi_fraction_->signal_toggled().connect([this] {
    if (updating_) return;
    settings_.fraction = mi_fraction_->get_active();
    updating_ = true;
    frac_btn_.set_active(settings_.fraction);
    frac_btn_.set_label(settings_.fraction ? "Fraction" : "Decimal");
    updating_ = false;
    refresh_preview();
    tape_view_.refresh();
  });
  view_menu->append(*mi_toolbar_);
  view_menu->append(*mi_fraction_);
  auto* view = Gtk::manage(new Gtk::MenuItem("_View", true));
  view->set_submenu(*view_menu);

  Gtk::RadioMenuItem::Group mode_group;
  mi_basic_ = Gtk::manage(new Gtk::RadioMenuItem(mode_group, "_Basic", true));
  mi_sci_ = Gtk::manage(new Gtk::RadioMenuItem(mode_group, "_Scientific", true));
  mi_prog_ = Gtk::manage(new Gtk::RadioMenuItem(mode_group, "_Programmer", true));
  mi_basic_->add_accelerator("activate", accel_, GDK_KEY_1, Gdk::CONTROL_MASK, Gtk::ACCEL_VISIBLE);
  mi_sci_->add_accelerator("activate", accel_, GDK_KEY_2, Gdk::CONTROL_MASK, Gtk::ACCEL_VISIBLE);
  mi_prog_->add_accelerator("activate", accel_, GDK_KEY_3, Gdk::CONTROL_MASK, Gtk::ACCEL_VISIBLE);
  mi_basic_->signal_toggled().connect([this] {
    if (!updating_ && mi_basic_->get_active()) set_face(0);
  });
  mi_sci_->signal_toggled().connect([this] {
    if (!updating_ && mi_sci_->get_active()) set_face(1);
  });
  mi_prog_->signal_toggled().connect([this] {
    if (!updating_ && mi_prog_->get_active()) set_face(2);
  });
  auto* mode_menu = Gtk::manage(new Gtk::Menu());
  mode_menu->append(*mi_basic_);
  mode_menu->append(*mi_sci_);
  mode_menu->append(*mi_prog_);
  auto* mode = Gtk::manage(new Gtk::MenuItem("_Mode", true));
  mode->set_submenu(*mode_menu);

  auto* help_menu = Gtk::manage(new Gtk::Menu());
  auto* examples = Gtk::manage(new Gtk::MenuItem("_Examples", true));
  examples->signal_activate().connect([this] { show_examples(); });
  auto* about = Gtk::manage(new Gtk::MenuItem("_About", true));
  about->add_accelerator("activate", accel_, GDK_KEY_F1, Gdk::ModifierType(0), Gtk::ACCEL_VISIBLE);
  about->signal_activate().connect([this] { show_about(); });
  auto* whats_new = Gtk::manage(new Gtk::MenuItem("_What's New", true));
  whats_new->signal_activate().connect([this] { show_whats_new(); });
  help_menu->append(*examples);
  help_menu->append(*whats_new);
  help_menu->append(*about);
  auto* help = Gtk::manage(new Gtk::MenuItem("_Help", true));
  help->set_submenu(*help_menu);

  menu_.append(*file);
  menu_.append(*edit);
  menu_.append(*view);
  menu_.append(*mode);
  menu_.append(*help);
}

void MainWindow::build_toolbar() {
  toolbar_.set_toolbar_style(Gtk::TOOLBAR_TEXT);
  toolbar_.set_icon_size(Gtk::ICON_SIZE_SMALL_TOOLBAR);
  sci_btn_.join_group(basic_btn_);
  prog_btn_.join_group(basic_btn_);
  basic_btn_.signal_toggled().connect([this] {
    if (!updating_ && basic_btn_.get_active()) set_face(0);
  });
  sci_btn_.signal_toggled().connect([this] {
    if (!updating_ && sci_btn_.get_active()) set_face(1);
  });
  prog_btn_.signal_toggled().connect([this] {
    if (!updating_ && prog_btn_.get_active()) set_face(2);
  });
  frac_btn_.set_active(settings_.fraction);
  frac_btn_.set_label(settings_.fraction ? "Fraction" : "Decimal");
  deg_btn_.set_active(settings_.degrees);
  deg_btn_.set_label(settings_.degrees ? "Degrees" : "Radians");
  frac_btn_.signal_toggled().connect([this] {
    if (updating_) return;
    settings_.fraction = frac_btn_.get_active();
    frac_btn_.set_label(settings_.fraction ? "Fraction" : "Decimal");
    updating_ = true;
    if (mi_fraction_) mi_fraction_->set_active(settings_.fraction);
    updating_ = false;
    refresh_preview();
    tape_view_.refresh();
  });
  deg_btn_.signal_toggled().connect([this] {
    if (updating_) return;
    settings_.degrees = deg_btn_.get_active();
    deg_btn_.set_label(settings_.degrees ? "Degrees" : "Radians");
    recalc();
    save_state();
  });
  toolbar_.append(basic_btn_);
  toolbar_.append(sci_btn_);
  toolbar_.append(prog_btn_);
  toolbar_.append(*Gtk::manage(new Gtk::SeparatorToolItem()));
  toolbar_.append(frac_btn_);
  toolbar_.append(deg_btn_);
  toolbar_.append(*Gtk::manage(new Gtk::SeparatorToolItem()));
  stop_btn_.set_sensitive(false);
  stop_btn_.set_tooltip_text("Stop the calculation");
  stop_btn_.signal_clicked().connect([this] {
    worker_.cancel();
    ++generation_;
    show_busy(false);
    set_status("Stopped");
  });
  toolbar_.append(stop_btn_);
  if (!settings_.show_toolbar) toolbar_.set_no_show_all(true);
}

void MainWindow::build_programmer() {
  for (Gtk::Label* label : {&hex_, &dec_, &oct_, &bin_}) {
    label->set_xalign(0);
    label->set_selectable(true);
    label->set_ellipsize(Pango::ELLIPSIZE_MIDDLE);
    label->set_max_width_chars(18);
    label->set_hexpand(true);
    label->get_style_context()->add_class("mono");
  }
  // The bit buttons show every bit. The BIN line ellipsizes so the page stays short.
  bin_.set_ellipsize(Pango::ELLIPSIZE_MIDDLE);
  bin_.set_max_width_chars(24);
  bin_.set_justify(Gtk::JUSTIFY_LEFT);
  auto* bases = Gtk::manage(new Gtk::Box(Gtk::ORIENTATION_VERTICAL, 1));
  bases->pack_start(hex_, Gtk::PACK_SHRINK);
  bases->pack_start(dec_, Gtk::PACK_SHRINK);
  bases->pack_start(oct_, Gtk::PACK_SHRINK);
  bases->pack_start(bin_, Gtk::PACK_SHRINK);

  base_dec_.join_group(base_hex_);
  base_oct_.join_group(base_hex_);
  base_bin_.join_group(base_hex_);
  bits16_.join_group(bits8_);
  bits32_.join_group(bits8_);
  bits64_.join_group(bits8_);
  if (settings_.prog_base == 16) base_hex_.set_active(true);
  else if (settings_.prog_base == 8) base_oct_.set_active(true);
  else if (settings_.prog_base == 2) base_bin_.set_active(true);
  else base_dec_.set_active(true);
  if (settings_.word_bits == 8) bits8_.set_active(true);
  else if (settings_.word_bits == 16) bits16_.set_active(true);
  else if (settings_.word_bits == 32) bits32_.set_active(true);
  else bits64_.set_active(true);
  signed_btn_.set_active(settings_.word_signed);

  auto on_base = [this] {
    if (updating_) return;
    if (base_hex_.get_active()) settings_.prog_base = 16;
    else if (base_oct_.get_active()) settings_.prog_base = 8;
    else if (base_bin_.get_active()) settings_.prog_base = 2;
    else settings_.prog_base = 10;
    if (prog_pad_) prog_pad_->set_input_base(settings_.prog_base);
    update_programmer(preview_);
  };
  base_hex_.signal_toggled().connect(on_base);
  base_dec_.signal_toggled().connect(on_base);
  base_oct_.signal_toggled().connect(on_base);
  base_bin_.signal_toggled().connect(on_base);

  auto on_bits = [this] {
    if (updating_) return;
    if (bits8_.get_active()) settings_.word_bits = 8;
    else if (bits16_.get_active()) settings_.word_bits = 16;
    else if (bits32_.get_active()) settings_.word_bits = 32;
    else settings_.word_bits = 64;
    relayout_bits();
    recalc();
  };
  bits8_.signal_toggled().connect(on_bits);
  bits16_.signal_toggled().connect(on_bits);
  bits32_.signal_toggled().connect(on_bits);
  bits64_.signal_toggled().connect(on_bits);
  signed_btn_.signal_toggled().connect([this] {
    if (updating_) return;
    settings_.word_signed = signed_btn_.get_active();
    recalc();
  });

  base_row_.pack_start(base_hex_, Gtk::PACK_SHRINK);
  base_row_.pack_start(base_dec_, Gtk::PACK_SHRINK);
  base_row_.pack_start(base_oct_, Gtk::PACK_SHRINK);
  base_row_.pack_start(base_bin_, Gtk::PACK_SHRINK);
  width_row_.pack_start(*Gtk::manage(new Gtk::Label("Width")), Gtk::PACK_SHRINK);
  width_row_.pack_start(bits8_, Gtk::PACK_SHRINK);
  width_row_.pack_start(bits16_, Gtk::PACK_SHRINK);
  width_row_.pack_start(bits32_, Gtk::PACK_SHRINK);
  width_row_.pack_start(bits64_, Gtk::PACK_SHRINK);
  width_row_.pack_start(signed_btn_, Gtk::PACK_SHRINK);

  bit_grid_.set_column_spacing(1);
  bit_grid_.set_row_spacing(0);
  for (int i = 0; i < 64; ++i) {
    auto* button = Gtk::manage(new Gtk::Button("0"));
    button->get_style_context()->add_class("bit");
    button->set_can_focus(false);
    button->set_tooltip_text("Bit " + std::to_string(i));
    const int bit = i;
    button->signal_clicked().connect([this, bit] { toggle_bit(bit); });
    bit_btns_.push_back(button);
  }
  relayout_bits();

  prog_box_.pack_start(*bases, Gtk::PACK_SHRINK);
  prog_box_.pack_start(base_row_, Gtk::PACK_SHRINK);
  prog_box_.pack_start(width_row_, Gtk::PACK_SHRINK);
  prog_box_.pack_start(bit_grid_, Gtk::PACK_SHRINK);
  if (prog_pad_) prog_pad_->set_input_base(settings_.prog_base);
}

void MainWindow::wire() {
  entry_.signal_changed().connect([this] {
    if (updating_) return;
    if (editing_ >= 0) {
      tape().set_line(editing_, entry_.get_text());
      recalc_from(editing_);
    }
    refresh_preview();
  });
  entry_.signal_activate().connect([this] { commit_entry(); });
  g_signal_connect(entry_.gobj(), "paste-clipboard", G_CALLBACK(paste_thunk), this);
  entry_.signal_key_press_event().connect([this](GdkEventKey* event) {
    if (basic_pad_) basic_pad_->flash_key(event->keyval);
    if (sci_pad_) sci_pad_->flash_key(event->keyval);
    if (prog_pad_) prog_pad_->flash_key(event->keyval);
    if (event->keyval == GDK_KEY_Escape) {
      if (busy_) {
        worker_.cancel();
        show_busy(false);
        set_status("Stopped");
        return true;
      }
      if (editing_ >= 0 && !tape().lines[static_cast<std::size_t>(editing_)].suggestion.empty()) {
        accept_suggestion(editing_);
        return true;
      }
      if (editing_ >= 0) cancel_edit();
      else entry_.set_text("");
      return true;
    }
    if (event->keyval == GDK_KEY_Tab && editing_ >= 0 &&
        !tape().lines[static_cast<std::size_t>(editing_)].suggestion.empty()) {
      accept_suggestion(editing_);
      return true;
    }
    if (event->keyval == GDK_KEY_Up && !tape().lines.empty()) {
      if (editing_ < 0) {
        if (!entry_.get_text().empty()) return false;
        begin_edit(static_cast<int>(tape().lines.size()) - 1);
        return true;
      }
      if (editing_ > 0) begin_edit(editing_ - 1);
      return true;
    }
    if (event->keyval == GDK_KEY_Down && editing_ >= 0) {
      if (editing_ + 1 < static_cast<int>(tape().lines.size())) begin_edit(editing_ + 1);
      return true;
    }
    if (event->keyval == GDK_KEY_F2 && !tape().lines.empty()) {
      begin_edit(0);
      return true;
    }
    if (event->keyval == GDK_KEY_Home && (event->state & GDK_CONTROL_MASK) && !tape().lines.empty()) {
      begin_edit(0);
      return true;
    }
    return false;
  });

  tape_view_.signal_edit_line.connect([this](int index) { begin_edit(index); });
  tape_view_.signal_copy.connect([this](const Glib::ustring& text) {
    Gtk::Clipboard::get()->set_text(text);
    set_status("Copied " + text.substr(0, std::min<Glib::ustring::size_type>(text.size(), 48)));
  });
  tape_view_.signal_scrub.connect([this](int index, const Glib::ustring& text) {
    if (!scrub_saved_) {
      push_undo();
      scrub_saved_ = true;
    }
    tape().set_line(index, text);
    recalc_from(index);
  });
  tape_view_.signal_scrub_done.connect([this] {
    scrub_saved_ = false;
    save_tape();
  });
  tape_view_.signal_accept_suggestion.connect([this](int index) { accept_suggestion(index); });
}

void MainWindow::load_session() {
  ensure_directories();
  settings_.load();
  const bool demo = std::getenv("LUNDUKE_CALC_DEMO") != nullptr;
  if (!demo && Glib::file_test(tape_path(), Glib::FILE_TEST_EXISTS)) {
    try {
      tape().deserialize(Glib::file_get_contents(tape_path()));
    } catch (const Glib::Error&) {
      tape().clear();
    }
  }
  if (const char* open_path = std::getenv("LUNDUKE_CALC_OPEN")) {
    try {
      tape().deserialize(Glib::file_get_contents(open_path));
      docs_[0].path = open_path;
      docs_[0].title = Glib::path_get_basename(open_path);
    } catch (const Glib::Error&) {
    }
  }
  if (demo) {
    tape().clear();
    const char* lines[] = {
        "rent = 1450", "rent * 12", "0.1 + 0.2", "1/3 + 1/6",
        "5 ft 11 in in cm", "3h 40m + 2h 35m", "15% of 84.20", "84.20 + 15%",
        "2^10", "100 km/h in mph"};
    for (const char* line : lines) tape().add_line(line);
  }
}

Options MainWindow::current_options() const {
  return settings_.options();
}

void MainWindow::recalc() {
  submit_calc(-1);
}

void MainWindow::recalc_from(int index) {
  submit_calc(index);
}

void MainWindow::submit_calc(int edited) {
  CalcRequest request;
  request.generation = ++generation_;
  request.doc = active_doc_;
  request.edited = edited;
  request.opt = current_options();
  request.inputs.reserve(tape().lines.size());
  for (const TapeLine& line : tape().lines) request.inputs.push_back(line.input);
  const std::string preview = entry_.get_text();
  if (!trim_copy(preview).empty()) {
    request.preview = preview;
    request.preview_at = editing_;
  }
  calc_pending_ = true;
  bool heavy = request.preview.find('!') != std::string::npos;
  for (const std::string& line : request.inputs) {
    if (line.find('!') != std::string::npos) heavy = true;
  }
  if (heavy) show_busy(true);
  else if (!busy_) {
    const auto gen = request.generation;
    Glib::signal_timeout().connect_once([this, gen] {
      if (calc_pending_ && gen == generation_) show_busy(true);
    }, 80);
  }
  worker_.submit(std::move(request));
}

void MainWindow::show_busy(bool on) {
  busy_ = on;
  stop_btn_.set_sensitive(on);
  if (on) {
    spinner_.set_no_show_all(false);
    spinner_.show();
    spinner_.start();
    set_status("Working…  Esc or Stop cancels");
  } else {
    spinner_.stop();
    spinner_.hide();
  }
}

void MainWindow::on_calc_done() {
  CalcResult result;
  bool applied = false;
  while (worker_.take(result)) {
    if (result.cancelled || result.generation != generation_ || result.doc != active_doc_) continue;
    if (result.lines.size() != tape().lines.size()) continue;
    for (std::size_t i = 0; i < result.lines.size(); ++i) {
      TapeLine& dst = tape().lines[i];
      const TapeLine& src = result.lines[i];
      if (dst.input != src.input) continue;
      dst.result = src.result;
      dst.error = src.error;
      dst.error_begin = src.error_begin;
      dst.error_end = src.error_end;
      dst.suggestion = src.suggestion;
      dst.kind = src.kind;
      dst.defined = src.defined;
      dst.refs = src.refs;
      dst.uses_ans = src.uses_ans;
      dst.uses_section = src.uses_section;
      dst.in_cycle = src.in_cycle;
      dst.analyzed = src.analyzed;
    }
    tape().env = result.lines.empty() ? Environment{} : tape().environment_before(static_cast<int>(tape().lines.size()));
    if (result.have_preview && result.preview.value.ok()) preview_ = result.preview.value;
    else if (result.have_preview) preview_ = result.preview.value;
    applied = true;
    if (result.have_preview) {
      const bool incomplete = result.preview.incomplete || trim_copy(entry_.get_text()).empty();
      std::string err;
      if (!incomplete && !result.preview.value.ok()) err = result.preview.value.error();
      pretty_.show_input(nullptr, result.preview.value, settings_.fraction, settings_.digits, incomplete,
                         entry_.get_text(), err);
      if (settings_.faceplate == 2 && tools_) tools_->show_value(result.preview.value, settings_.word_bits, settings_.word_signed);
    }
  }
  calc_pending_ = false;
  if (applied) {
    show_busy(false);
    tape_view_.refresh();
    refresh_status();
    if (std::getenv("LUNDUKE_CALC_SHOW") && !tape().lines.empty()) {
      const TapeLine& line = tape().lines.back();
      std::cerr << "line=" << line.input << " result=" << (line.error.empty() ? line.result.format(false, 12) : line.error)
                << "\n";
    }
  }
}

void MainWindow::refresh_preview() {
  const Options opt = current_options();
  const std::string text = entry_.get_text();
  const bool heavy = text.find('!') != std::string::npos || text.size() > 300;
  if (heavy) {
    if (editing_ < 0) submit_calc(-2);
    pretty_.show_input(engine_.parse(text, opt).root, Value(), true, settings_.digits, true, text, "");
    set_status("Working…  Esc or Stop cancels");
    return;
  }
  Environment env = editing_ >= 0 ? tape().environment_before(editing_) : tape().env;
  ParseOutput parsed = engine_.parse(text, current_options());
  EvalOutput ev = engine_.preview(text, env, opt);
  preview_ = ev.value;
  entry_truncated_ = ev.truncated;
  const bool incomplete = parsed.incomplete || ev.incomplete || trim_copy(text).empty();
  std::string err;
  if (!incomplete && !ev.value.ok()) err = ev.value.error();
  pretty_.show_input(std::move(parsed.root), ev.value, settings_.fraction, settings_.digits, incomplete,
                     text, err);
  if (settings_.faceplate == 2 && tools_) tools_->show_value(ev.value, settings_.word_bits, settings_.word_signed);
  if (settings_.faceplate == 2) update_programmer(ev.value);
  refresh_status();
}

void MainWindow::refresh_status() {
  const char* face = settings_.faceplate == 0 ? "Basic" : settings_.faceplate == 1 ? "Scientific" : "Programmer";
  std::string text = std::string(face) + "    ";
  text += settings_.degrees ? "Degrees" : "Radians";
  text += settings_.fraction ? "    Fractions" : "    Decimals";
  text += "    " + std::to_string(settings_.digits) + " digits";
  if (memory_set_ && !(memory_.is_rational() && memory_.q() == 0)) text += "    M";
  if (entry_truncated_) text += "    Truncated toward zero";
  if (editing_ >= 0) {
    text += "    Editing line " + std::to_string(editing_ + 1);
  } else if (preview_.ok() && !trim_copy(entry_.get_text()).empty()) {
    text += preview_.is_rational() ? "    Exact" : "    Approximate";
  }
  if (settings_.faceplate == 2) {
    text += settings_.word_signed ? "    Signed " : "    Unsigned ";
    text += std::to_string(settings_.word_bits) + "-bit";
  }
  status_.set_text(text);
}

void MainWindow::set_status(const Glib::ustring& text) {
  status_.set_text(text);
}

void MainWindow::ensure_pad(int face) {
  auto connect = [this](Keypad& pad) {
    pad.signal_insert.connect([this](const Glib::ustring& text) { insert_text(text); });
    pad.signal_action.connect([this](const Glib::ustring& action) { on_action(action); });
  };
  if (face == 0 && !basic_pad_) {
    basic_pad_ = std::make_unique<Keypad>(Keypad::Face::Basic);
    stack_.add(*basic_pad_, "basic");
    connect(*basic_pad_);
  } else if (face == 1 && !sci_pad_) {
    sci_pad_ = std::make_unique<Keypad>(Keypad::Face::Scientific);
    stack_.add(*sci_pad_, "sci");
    connect(*sci_pad_);
    sci_pad_->show_all();
  } else if (face == 2 && !prog_pad_) {
    prog_pad_ = std::make_unique<Keypad>(Keypad::Face::Programmer);
    stack_.add(*prog_pad_, "prog");
    connect(*prog_pad_);
    prog_pad_->set_input_base(settings_.prog_base);
    prog_pad_->show_all();
  }
}

void MainWindow::ensure_programmer() {
  if (tools_ready_) return;
  tools_ready_ = true;
  build_programmer();
  tools_ = std::make_unique<SideTools>();
  tools_->set_hexpand(true);
  tools_->set_vexpand(false);
  prog_box_.pack_start(*tools_, Gtk::PACK_SHRINK);
  // The classic word widgets were packed into prog_box_. Move them onto the Word page.
  std::vector<Gtk::Widget*> kids = prog_box_.get_children();
  for (Gtk::Widget* child : kids) {
    if (child == tools_.get()) continue;
    prog_box_.remove(*child);
    tools_->word_page().pack_start(*child, Gtk::PACK_SHRINK);
  }
  tools_->signal_insert.connect([this](const Glib::ustring& text) { insert_text(text); });
  tools_->signal_literal.connect([this](const std::string& literal) {
    updating_ = true;
    entry_.set_text(literal);
    entry_.set_position(static_cast<int>(literal.size()));
    updating_ = false;
    if (editing_ >= 0) {
      tape().set_line(editing_, literal);
      recalc_from(editing_);
    }
    refresh_preview();
  });
  if (const char* tool = std::getenv("LUNDUKE_CALC_TOOL")) tools_->select_page(tool);
  tools_->show_all();
}

void MainWindow::fit_paned() {
  int width = get_allocated_width();
  if (width < 400) width = settings_.width > 0 ? settings_.width : 800;
  int reserve = 400;
  if (settings_.faceplate == 1) reserve = 520;
  if (settings_.faceplate == 2) reserve = 580;
  int pos = width - reserve;
  if (pos < 140) pos = 140;
  const int current = paned_.get_position();
  if (current > 0 && current < pos) pos = current;
  paned_.set_position(pos);
}

void MainWindow::refit() {
  set_default_size(settings_.width, settings_.height);
  resize(settings_.width, settings_.height);
  if (get_window()) get_window()->resize(settings_.width, settings_.height);
  fit_paned();
}

namespace {

bool widget_inside(Gtk::Widget& root, Gtk::Widget& widget, const char* name, std::string& why) {
  if (!widget.get_visible() || !widget.get_mapped()) return true;
  int x = 0;
  int y = 0;
  if (!widget.translate_coordinates(root, 0, 0, x, y)) return true;
  const int right = x + widget.get_allocated_width();
  const int bottom = y + widget.get_allocated_height();
  const int limit_w = root.get_allocated_width();
  const int limit_h = root.get_allocated_height();
  if (x < -1 || y < -1 || right > limit_w + 1 || bottom > limit_h + 1) {
    std::ostringstream out;
    out << name << " at " << x << "," << y << " " << widget.get_allocated_width() << "x"
        << widget.get_allocated_height() << " outside " << limit_w << "x" << limit_h;
    why = out.str();
    return false;
  }
  return true;
}

}  // namespace

bool MainWindow::check_layout(std::string& why) {
  settings_.width = 800;
  settings_.height = 600;
  auto pump = [] {
    for (int i = 0; i < 40 && Gtk::Main::events_pending(); ++i) Gtk::Main::iteration(false);
  };
  refit();
  pump();
  struct Case {
    int face;
    const char* tool;
    const char* name;
  };
  const Case cases[] = {
      {0, nullptr, "basic"},
      {1, nullptr, "scientific"},
      {2, "word", "programmer-word"},
      {2, "float", "programmer-float"},
      {2, "ascii", "programmer-ascii"},
      {2, "fields", "programmer-fields"},
  };
  for (const Case& item : cases) {
    set_face(item.face);
    if (item.tool) {
      ensure_programmer();
      if (tools_) tools_->select_page(item.tool);
    }
    refit();
    queue_resize();
    pump();
    Gtk::Requisition minimum;
    Gtk::Requisition natural;
    root_.get_preferred_size(minimum, natural);
    Gtk::Requisition wmin;
    Gtk::Requisition wnat;
    get_preferred_size(wmin, wnat);
    const int allocated_w = get_allocated_width();
    const int allocated_h = get_allocated_height();
    std::cerr << item.name << " min=" << minimum.width << "x" << minimum.height
              << " natural=" << natural.width << "x" << natural.height << " window=" << wmin.width << "x"
              << wmin.height << "/" << wnat.width << "x" << wnat.height << " allocated=" << allocated_w << "x"
              << allocated_h << "\n";
    if (natural.width > 800 || natural.height > 600 || allocated_w > 800 || allocated_h > 600 || minimum.width > 800 ||
        minimum.height > 600 || wnat.width > 800 || wnat.height > 600 || wmin.height > 600 || wmin.width > 800) {
      std::ostringstream out;
      out << item.name << " does not fit 800x600: min " << minimum.width << "x" << minimum.height << " natural "
          << natural.width << "x" << natural.height << " allocated " << allocated_w << "x" << allocated_h;
      why = out.str();
      return false;
    }
    const bool placed = widget_inside(*this, entry_, "entry", why) &&
                        widget_inside(*this, stack_, "keypad", why) &&
                        widget_inside(*this, notebook_, "tape", why) &&
                        widget_inside(*this, pretty_scroll_, "preview", why) &&
                        widget_inside(*this, status_frame_, "status", why) &&
                        widget_inside(*this, toolbar_, "toolbar", why) &&
                        (settings_.faceplate != 2 || widget_inside(*this, prog_box_, "toolkit", why));
    if (!placed) {
      why = std::string(item.name) + ": " + why;
      return false;
    }
  }
  return true;
}

void MainWindow::set_face(int face) {
  if (face < 0 || face > 2) face = 0;
  ensure_pad(face);
  if (face == 2) ensure_programmer();
  settings_.faceplate = face;
  updating_ = true;
  basic_btn_.set_active(face == 0);
  sci_btn_.set_active(face == 1);
  prog_btn_.set_active(face == 2);
  if (mi_basic_) mi_basic_->set_active(face == 0);
  if (mi_sci_) mi_sci_->set_active(face == 1);
  if (mi_prog_) mi_prog_->set_active(face == 2);
  updating_ = false;
  pretty_scroll_.set_size_request(-1, face == 2 ? 32 : 140);
  fit_paned();
  stack_.set_visible_child(face == 0 ? "basic" : face == 1 ? "sci" : "prog");
  if (face == 2) {
    prog_box_.set_no_show_all(false);
    prog_box_.show_all();
    prog_box_.set_no_show_all(true);
    relayout_bits();
  } else {
    prog_box_.hide();
  }
  refresh_preview();
}

void MainWindow::relayout_bits() {
  for (Gtk::Button* button : bit_btns_) {
    if (button->get_parent() == &bit_grid_) bit_grid_.remove(*button);
  }
  const int n = settings_.word_bits;
  const int cols = n >= 32 ? 16 : n;
  for (int bit = 0; bit < n && bit < static_cast<int>(bit_btns_.size()); ++bit) {
    const int from_msb = n - 1 - bit;
    bit_grid_.attach(*bit_btns_[static_cast<std::size_t>(bit)], from_msb % cols, from_msb / cols, 1, 1);
    bit_btns_[static_cast<std::size_t>(bit)]->show();
  }
  for (int bit = n; bit < static_cast<int>(bit_btns_.size()); ++bit) {
    bit_btns_[static_cast<std::size_t>(bit)]->hide();
  }
}

void MainWindow::update_programmer(const Value& value) {
  WordView view = word_view(value, settings_.word_bits, settings_.word_signed);
  if (!view.ok) {
    hex_.set_text("HEX  —");
    dec_.set_text(view.error.empty() ? "DEC  —" : "DEC  " + view.error);
    oct_.set_text("OCT  —");
    bin_.set_text("BIN  —");
    for (Gtk::Button* button : bit_btns_) button->set_label("0");
    return;
  }
  hex_.set_text("HEX  " + view.hex);
  dec_.set_text("DEC  " + view.dec);
  oct_.set_text("OCT  " + view.oct);
  bin_.set_text("BIN  " + wrap_bin_groups(view.bin));
  for (int i = 0; i < static_cast<int>(view.bits.size()) && i < static_cast<int>(bit_btns_.size()); ++i) {
    bit_btns_[static_cast<std::size_t>(i)]->set_label(view.bits[static_cast<std::size_t>(i)] ? "1" : "0");
  }
}

void MainWindow::toggle_bit(int bit) {
  WordView view = word_view(preview_.ok() ? preview_ : Value::rational(0), settings_.word_bits,
                            settings_.word_signed);
  if (!view.ok) {
    view = word_view(Value::rational(0), settings_.word_bits, settings_.word_signed);
  }
  if (bit < 0 || bit >= static_cast<int>(view.bits.size())) return;
  view.bits[static_cast<std::size_t>(bit)] = view.bits[static_cast<std::size_t>(bit)] ? 0 : 1;
  const std::string lit = literal_for_bits(view.bits, settings_.prog_base, settings_.word_signed);
  updating_ = true;
  entry_.set_text(lit);
  entry_.set_position(static_cast<int>(entry_.get_text().size()));
  updating_ = false;
  if (editing_ >= 0) {
    tape().set_line(editing_, entry_.get_text());
    recalc();
  }
  refresh_preview();
  entry_.grab_focus();
}

void MainWindow::insert_text(const Glib::ustring& text) {
  int pos = entry_.get_position();
  entry_.insert_text(text, static_cast<int>(text.bytes()), pos);
  entry_.set_position(pos);
  entry_.grab_focus();
}

void MainWindow::on_action(const Glib::ustring& action) {
  if (action == "equals") {
    commit_entry();
  } else if (action == "clear") {
    if (editing_ >= 0) cancel_edit();
    entry_.set_text("");
    entry_.grab_focus();
  } else if (action == "backspace") {
    const int pos = entry_.get_position();
    if (pos > 0) entry_.delete_text(pos - 1, pos);
    entry_.grab_focus();
  } else if (action == "negate") {
    const Glib::ustring t = entry_.get_text();
    if (t.empty()) {
      entry_.set_text("-");
    } else if (t.size() >= 3 && t[0] == '-' && t[1] == '(' && t[t.size() - 1] == ')') {
      entry_.set_text(t.substr(2, t.size() - 3));
    } else {
      entry_.set_text("-(" + t + ")");
    }
    entry_.set_position(static_cast<int>(entry_.get_text().size()));
    entry_.grab_focus();
  } else if (action == "mem-store") {
    if (!preview_.ok()) {
      set_status("Nothing to store");
      return;
    }
    memory_ = preview_;
    memory_set_ = true;
    refresh_status();
    set_status("Stored in memory");
  } else if (action == "mem-add") {
    if (!preview_.ok()) return;
    if (!memory_set_) memory_ = Value::rational(0);
    memory_ = add_values(memory_, preview_, current_options());
    memory_set_ = true;
    refresh_status();
  } else if (action == "mem-clear") {
    memory_ = Value::rational(0);
    memory_set_ = false;
    refresh_status();
  } else if (action == "mem-recall") {
    if (!memory_set_) {
      set_status("Memory is empty");
      return;
    }
    insert_text(memory_.edit_text(settings_.fraction, settings_.digits));
  }
}

void MainWindow::commit_entry() {
  if (editing_ >= 0) {
    std::string text = entry_.get_text();
    if (settings_.faceplate == 2) text = canonicalize_input(text, settings_.prog_base);
    tape().set_line(editing_, text);
    edit_saved_ = false;
    editing_ = -1;
    tape_view_.set_editing(-1);
    updating_ = true;
    entry_.set_text("");
    updating_ = false;
    recalc();
    save_tape();
    tape_view_.scroll_to_bottom();
    set_status("Line updated");
    return;
  }
  std::string text = trim_copy(entry_.get_text());
  if (text.empty()) return;
  if (settings_.faceplate == 2) text = canonicalize_input(text, settings_.prog_base);
  push_undo();
  tape().add_line(text);
  updating_ = true;
  entry_.set_text("");
  updating_ = false;
  recalc();
  save_tape();
  tape_view_.scroll_to_bottom();
}

void MainWindow::begin_edit(int index) {
  if (index < 0 || index >= static_cast<int>(tape().lines.size())) return;
  editing_ = index;
  edit_original_ = tape().lines[static_cast<std::size_t>(index)].input;
  const auto undo_before = undo_.size();
  push_undo();
  edit_saved_ = undo_.size() != undo_before;
  updating_ = true;
  entry_.set_text(edit_original_);
  entry_.set_position(static_cast<int>(edit_original_.size()));
  updating_ = false;
  tape_view_.set_editing(index);
  entry_.grab_focus();
  refresh_preview();
  set_status("Editing line " + std::to_string(index + 1) + " — Enter keeps it, Esc puts it back");
}

void MainWindow::cancel_edit() {
  if (editing_ < 0) return;
  tape().set_line(editing_, edit_original_);
  if (edit_saved_ && !undo_.empty()) undo_.pop_back();
  edit_saved_ = false;
  editing_ = -1;
  tape_view_.set_editing(-1);
  updating_ = true;
  entry_.set_text("");
  updating_ = false;
  recalc();
}

Environment MainWindow::env_before(int index) const {
  return tape().environment_before(index);
}

void MainWindow::save_tape() {
  ensure_directories();
  const std::string text = tape().serialize();
  try {
    if (active_doc_ == 0) Glib::file_set_contents(tape_path(), text);
    const std::string& path = docs_[static_cast<std::size_t>(active_doc_)].path;
    if (!path.empty()) Glib::file_set_contents(path, text);
    else if (active_doc_ != 0) {
      const std::string fallback = Glib::build_filename(data_directory(), "tape-" + std::to_string(active_doc_ + 1) + ".tape");
      Glib::file_set_contents(fallback, text);
    }
  } catch (const Glib::Error&) {
  }
}

void MainWindow::save_state() {
  int w = 0;
  int h = 0;
  get_size(w, h);
  if (w > 0 && h > 0) {
    settings_.width = w;
    settings_.height = h;
  }
  settings_.paned = paned_.get_position();
  settings_.save();
  save_tape();
}

void MainWindow::clear_tape() {
  if (!tape().lines.empty()) {
    Gtk::MessageDialog dlg(*this, "Clear the whole tape?", false, Gtk::MESSAGE_QUESTION, Gtk::BUTTONS_NONE, true);
    dlg.set_secondary_text("The lines on the paper tape will be erased from this session.");
    dlg.add_button("_Cancel", Gtk::RESPONSE_CANCEL);
    dlg.add_button("_Clear", Gtk::RESPONSE_OK);
    if (dlg.run() != Gtk::RESPONSE_OK) return;
  }
  push_undo();
  editing_ = -1;
  tape().clear();
  recalc();
  save_tape();
}

void MainWindow::open_tape() {
  Gtk::FileChooserDialog dlg(*this, "Open a tape", Gtk::FILE_CHOOSER_ACTION_OPEN);
  auto filter = Gtk::FileFilter::create();
  filter->set_name("Lunduke tapes");
  filter->add_pattern("*.tape");
  filter->add_pattern("*.txt");
  dlg.add_filter(filter);
  dlg.add_button("_Cancel", Gtk::RESPONSE_CANCEL);
  dlg.add_button("_Open", Gtk::RESPONSE_ACCEPT);
  if (dlg.run() != Gtk::RESPONSE_ACCEPT) return;
  const std::string path = dlg.get_filename();
  try {
    const std::string text = Glib::file_get_contents(path);
    if (!tape().lines.empty() || !docs_[static_cast<std::size_t>(active_doc_)].path.empty()) new_tape_tab();
    tape().deserialize(text);
    docs_[static_cast<std::size_t>(active_doc_)].path = path;
    docs_[static_cast<std::size_t>(active_doc_)].title = Glib::path_get_basename(path);
    notebook_.set_tab_label_text(tape_view_, docs_[static_cast<std::size_t>(active_doc_)].title);
    remember_recent(path);
    editing_ = -1;
    recalc();
    tape_view_.scroll_to_bottom();
  } catch (const Glib::Error& err) {
    set_status(err.what());
  }
}

void MainWindow::save_tape_as() {
  Gtk::FileChooserDialog dlg(*this, "Save tape as text", Gtk::FILE_CHOOSER_ACTION_SAVE);
  dlg.set_do_overwrite_confirmation(true);
  dlg.set_current_name("tape.tape");
  auto filter = Gtk::FileFilter::create();
  filter->set_name("Lunduke tapes");
  filter->add_pattern("*.tape");
  filter->add_pattern("*.txt");
  dlg.add_filter(filter);
  dlg.add_button("_Cancel", Gtk::RESPONSE_CANCEL);
  dlg.add_button("_Save", Gtk::RESPONSE_ACCEPT);
  if (dlg.run() != Gtk::RESPONSE_ACCEPT) return;
  try {
    const std::string path = dlg.get_filename();
    Glib::file_set_contents(path, tape().serialize());
    docs_[static_cast<std::size_t>(active_doc_)].path = path;
    docs_[static_cast<std::size_t>(active_doc_)].title = Glib::path_get_basename(path);
    notebook_.set_tab_label_text(tape_view_, docs_[static_cast<std::size_t>(active_doc_)].title);
    remember_recent(path);
    if (active_doc_ == 0) Glib::file_set_contents(tape_path(), tape().serialize());
    set_status("Wrote " + path);
  } catch (const Glib::Error& err) {
    set_status(err.what());
  }
}

void MainWindow::draw_tape_page(const Glib::RefPtr<Gtk::PrintContext>& ctx, int page, const PagePlan& plan) {
  auto cr = ctx->get_cairo_context();
  auto layout = create_pango_layout("");
  layout->set_font_description(Pango::FontDescription("DejaVu Sans Mono 10"));
  const double width = std::max(120.0, ctx->get_width() - 80.0);
  layout->set_width(static_cast<int>(width * PANGO_SCALE));
  layout->set_ellipsize(Pango::ELLIPSIZE_END);
  cr->set_source_rgb(0.1, 0.1, 0.1);
  double y = plan.top;
  const int begin = page * plan.lines_per_page;
  const int end = std::min(begin + plan.lines_per_page, static_cast<int>(tape().lines.size()));
  for (int i = begin; i < end; ++i) {
    if (y + plan.row > ctx->get_height() - plan.bottom) break;
    const TapeLine& line = tape().lines[static_cast<std::size_t>(i)];
    layout->set_text(line.input);
    cr->move_to(40, y);
    layout->show_in_cairo_context(cr);
    const std::string result = line.error.empty() ? line.result.edit_text(settings_.fraction, settings_.digits)
                                                  : line.error;
    layout->set_text("    = " + result);
    cr->move_to(40, y + 14);
    layout->show_in_cairo_context(cr);
    y += plan.row;
  }
}

void MainWindow::print_tape() {
  auto op = Gtk::PrintOperation::create();
  op->set_job_name("Lunduke Calculator tape");
  auto plan = std::make_shared<PagePlan>();
  op->signal_begin_print().connect([op, plan, this](const Glib::RefPtr<Gtk::PrintContext>& ctx) {
    *plan = plan_pages(static_cast<int>(tape().lines.size()), ctx->get_height());
    op->set_n_pages(plan->pages);
  });
  op->signal_draw_page().connect([this, plan](const Glib::RefPtr<Gtk::PrintContext>& ctx, int page) {
    draw_tape_page(ctx, page, *plan);
  });
  op->run(Gtk::PRINT_OPERATION_ACTION_PRINT_DIALOG, *this);
}

void MainWindow::export_pdf(const std::string& path) {
  auto op = Gtk::PrintOperation::create();
  op->set_export_filename(path);
  op->set_job_name("Lunduke Calculator tape");
  auto plan = std::make_shared<PagePlan>();
  op->signal_begin_print().connect([op, plan, this](const Glib::RefPtr<Gtk::PrintContext>& ctx) {
    *plan = plan_pages(static_cast<int>(tape().lines.size()), ctx->get_height());
    op->set_n_pages(plan->pages);
  });
  op->signal_draw_page().connect([this, plan](const Glib::RefPtr<Gtk::PrintContext>& ctx, int page) {
    draw_tape_page(ctx, page, *plan);
  });
  try {
    op->run(Gtk::PRINT_OPERATION_ACTION_EXPORT, *this);
  } catch (const Glib::Error& err) {
    std::cerr << err.what() << "\n";
  }
}

void MainWindow::show_preferences() {
  Gtk::Dialog dlg("Preferences", *this, true);
  dlg.add_button("_Close", Gtk::RESPONSE_CLOSE);
  auto* box = dlg.get_content_area();
  auto* row = Gtk::manage(new Gtk::Box(Gtk::ORIENTATION_HORIZONTAL, 8));
  row->pack_start(*Gtk::manage(new Gtk::Label("Approximate digits")), Gtk::PACK_SHRINK);
  auto* spin = Gtk::manage(new Gtk::SpinButton(1, 0));
  spin->set_range(1, 100000);
  spin->set_increments(1, 10);
  spin->set_value(settings_.digits);
  row->pack_start(*spin, Gtk::PACK_SHRINK);
  box->pack_start(*row, Gtk::PACK_SHRINK);
  auto* note = Gtk::manage(new Gtk::Label("Exact results such as 0.1 + 0.2 stay exact.\n"
                                          "This is how many digits pi and other irrationals show."));
  note->set_xalign(0);
  box->pack_start(*note, Gtk::PACK_SHRINK);
  auto* group = Gtk::manage(new Gtk::CheckButton("Group digits in results"));
  group->set_active(settings_.group_digits);
  box->pack_start(*group, Gtk::PACK_SHRINK);
  auto* dpi_row = Gtk::manage(new Gtk::Box(Gtk::ORIENTATION_HORIZONTAL, 8));
  dpi_row->pack_start(*Gtk::manage(new Gtk::Label("Screen dpi for px")), Gtk::PACK_SHRINK);
  auto* dpi = Gtk::manage(new Gtk::SpinButton(1, 0));
  dpi->set_range(36, 600);
  dpi->set_value(settings_.dpi);
  dpi_row->pack_start(*dpi, Gtk::PACK_SHRINK);
  dpi_row->pack_start(*Gtk::manage(new Gtk::Label("em (px)")), Gtk::PACK_SHRINK);
  auto* em = Gtk::manage(new Gtk::SpinButton(1, 0));
  em->set_range(1, 256);
  em->set_value(settings_.em_px);
  dpi_row->pack_start(*em, Gtk::PACK_SHRINK);
  box->pack_start(*dpi_row, Gtk::PACK_SHRINK);
  box->set_margin_start(12);
  box->set_margin_end(12);
  box->set_margin_top(12);
  box->set_margin_bottom(12);
  box->set_spacing(8);
  dlg.show_all();
  dlg.run();
  const int digits = static_cast<int>(spin->get_value());
  const bool grouped = group->get_active();
  const int dpi_value = static_cast<int>(dpi->get_value());
  const int em_value = static_cast<int>(em->get_value());
  if (digits != settings_.digits || grouped != settings_.group_digits || dpi_value != settings_.dpi ||
      em_value != settings_.em_px) {
    settings_.digits = digits;
    settings_.group_digits = grouped;
    settings_.dpi = dpi_value;
    settings_.em_px = em_value;
    recalc();
    save_state();
  }
}

void MainWindow::show_about() {
  Gtk::AboutDialog dlg;
  dlg.set_transient_for(*this);
  dlg.set_program_name(LC_APP_NAME);
  dlg.set_version(LC_VERSION);
  dlg.set_copyright("Copyright © 2026 LCOS");
  dlg.set_comments("An exact desktop calculator for LCOS.\n"
                   "No network, no accounts, and no telemetry.");
  dlg.set_license_type(Gtk::LICENSE_GPL_3_0);
  dlg.set_authors({"LCOS <lcos@lunduke.com>"});
  std::vector<std::string> paths = {
      "data/icons/hicolor/128x128/apps/org.lunduke.Calculator.png",
      "/usr/share/icons/hicolor/128x128/apps/org.lunduke.Calculator.png",
  };
  char exe[4096];
  const ssize_t n = ::readlink("/proc/self/exe", exe, sizeof(exe) - 1);
  if (n > 0) {
    exe[n] = '\0';
    std::string dir(exe);
    const auto slash = dir.rfind('/');
    if (slash != std::string::npos) dir.resize(slash);
    paths.insert(paths.begin(), dir + "/../data/icons/hicolor/128x128/apps/org.lunduke.Calculator.png");
    paths.insert(paths.begin(), dir + "/../../data/icons/hicolor/128x128/apps/org.lunduke.Calculator.png");
  }
  for (const std::string& path : paths) {
    if (!Glib::file_test(path, Glib::FILE_TEST_EXISTS)) continue;
    try {
      dlg.set_logo(Gdk::Pixbuf::create_from_file(path));
      break;
    } catch (const Glib::Error&) {
    }
  }
  dlg.run();
}

TapeMemento MainWindow::capture_tape() const {
  TapeMemento m;
  m.lines.reserve(tape().lines.size());
  for (const TapeLine& line : tape().lines) m.lines.push_back(line.input);
  return m;
}

void MainWindow::update_history_menu() {
  if (mi_undo_) mi_undo_->set_sensitive(!undo_.empty());
  if (mi_redo_) mi_redo_->set_sensitive(!redo_.empty());
}

void MainWindow::push_undo() {
  if (history_lock_) return;
  TapeMemento now = capture_tape();
  if (!undo_.empty() && undo_.back().lines == now.lines) return;
  undo_.push_back(std::move(now));
  if (undo_.size() > 100) undo_.erase(undo_.begin());
  redo_.clear();
  update_history_menu();
}

void MainWindow::restore_tape(const TapeMemento& m) {
  history_lock_ = true;
  editing_ = -1;
  edit_saved_ = false;
  tape_view_.set_editing(-1);
  tape().clear();
  for (const std::string& line : m.lines) tape().add_line(line);
  updating_ = true;
  entry_.set_text("");
  updating_ = false;
  recalc();
  save_tape();
  history_lock_ = false;
  update_history_menu();
  set_status(undo_.empty() ? "Nothing to undo" : "Tape restored");
}

void MainWindow::undo_tape() {
  if (undo_.empty()) return;
  redo_.push_back(capture_tape());
  TapeMemento m = undo_.back();
  undo_.pop_back();
  restore_tape(m);
  set_status("Undone");
}

void MainWindow::redo_tape() {
  if (redo_.empty()) return;
  undo_.push_back(capture_tape());
  TapeMemento m = redo_.back();
  redo_.pop_back();
  restore_tape(m);
  set_status("Redone");
}

void MainWindow::copy_result_or_selection() {
  int start = 0;
  int end = 0;
  if (entry_.get_selection_bounds(start, end)) {
    entry_.copy_clipboard();
    set_status("Copied the selection");
    return;
  }
  if (preview_.ok() && !trim_copy(entry_.get_text()).empty()) {
    Gtk::Clipboard::get()->set_text(preview_.edit_text(settings_.fraction, settings_.digits));
    set_status("Copied the current result");
  }
}

void MainWindow::show_examples() {
  Gtk::Dialog dlg("Example expressions", *this, true);
  dlg.add_button("_Close", Gtk::RESPONSE_CLOSE);
  dlg.set_default_size(520, 420);
  auto* scroll = Gtk::manage(new Gtk::ScrolledWindow());
  scroll->set_policy(Gtk::POLICY_NEVER, Gtk::POLICY_AUTOMATIC);
  auto* box = Gtk::manage(new Gtk::Box(Gtk::ORIENTATION_VERTICAL, 4));
  box->set_margin_start(8);
  box->set_margin_end(8);
  box->set_margin_top(8);
  box->set_margin_bottom(8);
  for (const auto& example : kExamples) {
    auto* button = Gtk::manage(new Gtk::Button(std::string(example[0]) + "\n" + example[1]));
    button->set_halign(Gtk::ALIGN_FILL);
    button->get_child()->set_halign(Gtk::ALIGN_START);
    const std::string expr = example[0];
    button->signal_clicked().connect([this, expr, &dlg] {
      updating_ = true;
      entry_.set_text(expr);
      updating_ = false;
      refresh_preview();
      entry_.grab_focus();
      dlg.response(Gtk::RESPONSE_CLOSE);
    });
    box->pack_start(*button, Gtk::PACK_SHRINK);
  }
  scroll->add(*box);
  dlg.get_content_area()->pack_start(*scroll, Gtk::PACK_EXPAND_WIDGET);
  dlg.show_all();
  dlg.run();
}

void MainWindow::accept_suggestion(int index) {
  if (index < 0 || index >= static_cast<int>(tape().lines.size())) return;
  TapeLine& line = tape().lines[static_cast<std::size_t>(index)];
  if (line.suggestion.empty() || line.error_begin < 0 || line.error_end < line.error_begin ||
      line.error_end > static_cast<int>(line.input.size())) {
    return;
  }
  push_undo();
  line.input = line.input.substr(0, static_cast<std::size_t>(line.error_begin)) + line.suggestion +
               line.input.substr(static_cast<std::size_t>(line.error_end));
  if (editing_ == index) {
    updating_ = true;
    entry_.set_text(line.input);
    updating_ = false;
  }
  recalc_from(index);
  set_status("Used " + line.suggestion);
}

void MainWindow::reparent_tape() {
  if (active_doc_ < 0 || active_doc_ >= static_cast<int>(tape_pages_.size())) return;
  Gtk::Box* page = tape_pages_[static_cast<std::size_t>(active_doc_)];
  if (tape_view_.get_parent() && tape_view_.get_parent() != page) {
    tape_view_.get_parent()->remove(tape_view_);
  }
  if (!tape_view_.get_parent()) page->pack_start(tape_view_, Gtk::PACK_EXPAND_WIDGET);
  tape_view_.show();
  page->show();
}

void MainWindow::new_tape_tab() {
  TapeDoc doc;
  doc.title = "Tape " + std::to_string(docs_.size() + 1);
  docs_.push_back(std::move(doc));
  auto* page = Gtk::manage(new Gtk::Box(Gtk::ORIENTATION_VERTICAL));
  tape_pages_.push_back(page);
  updating_ = true;
  active_doc_ = static_cast<int>(docs_.size()) - 1;
  notebook_.append_page(*page, docs_[static_cast<std::size_t>(active_doc_)].title);
  reparent_tape();
  page->show_all();
  notebook_.set_current_page(active_doc_);
  updating_ = false;
  editing_ = -1;
  tape_view_.bind(&tape(), &settings_);
  tape_view_.refresh();
  recalc();
}

void MainWindow::close_tape_tab() {
  if (docs_.size() <= 1) {
    clear_tape();
    docs_[0].path.clear();
    docs_[0].title = "Tape";
    notebook_.set_tab_label_text(tape_view_, "Tape");
    return;
  }
  const int closing = active_doc_;
  if (tape_view_.get_parent()) tape_view_.get_parent()->remove(tape_view_);
  docs_.erase(docs_.begin() + closing);
  if (closing >= 0 && closing < static_cast<int>(tape_pages_.size())) {
    tape_pages_.erase(tape_pages_.begin() + closing);
  }
  if (active_doc_ >= static_cast<int>(docs_.size())) active_doc_ = static_cast<int>(docs_.size()) - 1;
  updating_ = true;
  if (notebook_.get_n_pages() > closing) notebook_.remove_page(closing);
  notebook_.set_current_page(active_doc_);
  reparent_tape();
  updating_ = false;
  tape_view_.bind(&tape(), &settings_);
  recalc();
}

void MainWindow::switch_doc(int index) {
  if (index < 0 || index >= static_cast<int>(docs_.size()) || index == active_doc_) return;
  ++generation_;
  worker_.cancel();
  active_doc_ = index;
  editing_ = -1;
  tape_view_.set_editing(-1);
  reparent_tape();
  tape_view_.bind(&tape(), &settings_);
  const std::string& title = docs_[static_cast<std::size_t>(index)].title;
  notebook_.set_tab_label_text(tape_view_, title);
  recalc();
}

void MainWindow::remember_recent(const std::string& path) {
  if (path.empty()) return;
  std::vector<std::string> next;
  next.push_back(path);
  for (const std::string& old : settings_.recent) {
    if (old != path) next.push_back(old);
    if (next.size() == 8) break;
  }
  settings_.recent = std::move(next);
  settings_.save();
  rebuild_recent_menu();
}

void MainWindow::rebuild_recent_menu() {
  if (!recent_menu_) return;
  for (Gtk::Widget* child : recent_menu_->get_children()) recent_menu_->remove(*child);
  if (settings_.recent.empty()) {
    auto* empty = Gtk::manage(new Gtk::MenuItem("(none)"));
    empty->set_sensitive(false);
    recent_menu_->append(*empty);
  }
  for (const std::string& path : settings_.recent) {
    auto* item = Gtk::manage(new Gtk::MenuItem(Glib::path_get_basename(path)));
    item->signal_activate().connect([this, path] {
      try {
        new_tape_tab();
        tape().deserialize(Glib::file_get_contents(path));
        docs_[static_cast<std::size_t>(active_doc_)].path = path;
        docs_[static_cast<std::size_t>(active_doc_)].title = Glib::path_get_basename(path);
        notebook_.set_tab_label_text(tape_view_, docs_[static_cast<std::size_t>(active_doc_)].title);
        recalc();
      } catch (const Glib::Error& err) {
        set_status(err.what());
      }
    });
    recent_menu_->append(*item);
  }
  recent_menu_->show_all();
}

void MainWindow::paste_thunk(GtkEntry* entry, gpointer data) {
  auto* self = static_cast<MainWindow*>(data);
  if (self->handle_paste()) g_signal_stop_emission_by_name(entry, "paste-clipboard");
}

bool MainWindow::handle_paste() {
  Glib::ustring clip = Gtk::Clipboard::get()->wait_for_text();
  if (clip.empty()) return false;
  const SmartPaste parsed = interpret_paste(clip);
  if (parsed.column && parsed.numbers.size() >= 2) {
    offer_column_paste(parsed.numbers);
    return true;
  }
  if (parsed.single) {
    int pos = entry_.get_position();
    entry_.insert_text(parsed.text, static_cast<int>(parsed.text.size()), pos);
    entry_.set_position(pos);
    return true;
  }
  return false;
}

void MainWindow::offer_column_paste(const std::vector<std::string>& numbers) {
  Gtk::MessageDialog dlg(*this, "Paste this column of numbers?", false, Gtk::MESSAGE_QUESTION, Gtk::BUTTONS_NONE, true);
  dlg.set_secondary_text(std::to_string(numbers.size()) + " numbers. Add each as its own line, or insert their sum.");
  dlg.add_button("_Cancel", Gtk::RESPONSE_CANCEL);
  dlg.add_button("Insert _sum", Gtk::RESPONSE_ACCEPT);
  dlg.add_button("Add _lines", Gtk::RESPONSE_YES);
  const int response = dlg.run();
  if (response == Gtk::RESPONSE_CANCEL) return;
  push_undo();
  if (response == Gtk::RESPONSE_YES) {
    for (const std::string& number : numbers) tape().add_line(number);
  } else if (response == Gtk::RESPONSE_ACCEPT) {
    std::string expr;
    for (std::size_t i = 0; i < numbers.size(); ++i) {
      if (i) expr += "+";
      expr += numbers[i];
    }
    tape().add_line(expr);
  } else {
    return;
  }
  recalc();
  tape_view_.scroll_to_bottom();
}

void MainWindow::show_whats_new() {
  Gtk::MessageDialog dlg(*this, "What's new in 1.2", false, Gtk::MESSAGE_INFO, Gtk::BUTTONS_CLOSE, true);
  dlg.set_secondary_text(
      "Calculations run in the background and Esc or Stop cancels a long one.\n"
      "Editing a line recalculates only the lines that depend on it.\n"
      "Tapes are notebooks: headings (#), comments (//), sum above, total, and average above.\n"
      "File > New Tape opens another tab. Tapes save as plain .tape text.\n"
      "Drag a number and every dependent line follows.\n"
      "Results line up on the decimal, negatives are carbon red, and units are muted.\n"
      "A mistake is underlined, with a suggestion you can accept with a click or Tab.\n"
      "Pasting $1,234.56 or a column of numbers is cleaned up, or offered as a sum.\n"
      "Phrases: 20% off 80, 15 is what % of 60, tip 18% on 64.20 split 3, % change from 50 to 60.\n"
      "New units cover data rates, UK fuel economy, cooking densities, and type (pt, px, em).\n"
      "Programmer mode adds a float bit inspector, an ASCII table, and named bit fields.");
  dlg.run();
}

}  // namespace lc

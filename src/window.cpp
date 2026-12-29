// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 LCOS <lcos@lunduke.com>

#include "window.hpp"

#include "editops.hpp"
#include "iconpath.hpp"
#include "pagelayout.hpp"
#include "parse.hpp"
#include "paste.hpp"
#include "text.hpp"
#include "version.hpp"

#include <glibmm/miscutils.h>

#include <gdkmm/monitor.h>
#include <gdkmm/pixbuf.h>
#include <gdkmm/rectangle.h>
#include <gdkmm/window.h>
#include <glib.h>

#include <gtkmm/filefilter.h>

#include <gdk/gdkkeysyms.h>
#include <gtk/gtk.h>
#include <glibmm/fileutils.h>
#include <glibmm/keyfile.h>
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
#include <exception>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <sys/stat.h>
#include <unistd.h>
#include <vector>

namespace lc {

namespace {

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

bool ascii_word_char(char c) {
  return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_';
}

bool ascii_ieq_at(const std::string& text, int at, const char* word) {
  const int n = static_cast<int>(std::char_traits<char>::length(word));
  if (at < 0 || at + n > static_cast<int>(text.size())) return false;
  for (int i = 0; i < n; ++i) {
    char c = text[static_cast<std::size_t>(at + i)];
    if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    if (c != word[i]) return false;
  }
  const bool left_ok = at == 0 || !ascii_word_char(text[static_cast<std::size_t>(at - 1)]);
  const bool right_ok = at + n >= static_cast<int>(text.size()) ||
                        !ascii_word_char(text[static_cast<std::size_t>(at + n)]);
  return left_ok && right_ok;
}

int prev_non_space(const std::string& text, int at) {
  int j = at - 1;
  while (j >= 0 && (text[static_cast<std::size_t>(j)] == ' ' || text[static_cast<std::size_t>(j)] == '\t')) {
    --j;
  }
  return j;
}

bool ends_with_word_op(const std::string& text, int at) {
  static const char* kOps[] = {"and", "or", "xor", "shl", "shr", "mod", "not", nullptr};
  for (int i = 0; kOps[i]; ++i) {
    const int n = static_cast<int>(std::char_traits<char>::length(kOps[i]));
    if (at + 1 >= n && ascii_ieq_at(text, at + 1 - n, kOps[i])) return true;
  }
  return false;
}

bool unary_minus_site(const std::string& text, int at) {
  const int j = prev_non_space(text, at);
  if (j < 0) return true;
  const char prev = text[static_cast<std::size_t>(j)];
  if (prev == '+' || prev == '-' || prev == '*' || prev == '/' || prev == '^' || prev == '(' || prev == '<' ||
      prev == '>') {
    return true;
  }
  return ends_with_word_op(text, j);
}

bool same_tape_memento(const TapeMemento& a, const TapeMemento& b);

std::string session_manifest_path() {
  return Glib::build_filename(data_directory(), "session.ini");
}

std::string session_tape_file(int index) {
  if (index <= 0) return tape_path();
  return Glib::build_filename(data_directory(), "tape-" + std::to_string(index + 1) + ".tape");
}

std::string session_rpn_file(int index) {
  if (index <= 0) return Glib::build_filename(data_directory(), "tape.rpn");
  return Glib::build_filename(data_directory(), "tape-" + std::to_string(index + 1) + ".rpn");
}

std::string session_prpn_file(int index) {
  if (index <= 0) return Glib::build_filename(data_directory(), "tape.prpn");
  return Glib::build_filename(data_directory(), "tape-" + std::to_string(index + 1) + ".prpn");
}

Value parse_saved_value(const Engine& engine, const std::string& text) {
  if (text.empty()) return Value::rational(0);
  Environment env;
  Options opt;
  opt.digits = 1000;
  EvalOutput ev = engine.preview(text, env, opt);
  if (ev.value.ok()) return ev.value;
  return Value::rational(0);
}

std::string serialize_rpn(const RpnSnapshot& snap) {
  std::ostringstream out;
  out << "# lunduke-calculator rpn 1\n";
  out << "filled " << snap.filled << "\n";
  out << "lift " << (snap.lift_enabled ? 1 : 0) << "\n";
  out << "entering " << (snap.entering ? 1 : 0) << "\n";
  out << "used " << (snap.used ? 1 : 0) << "\n";
  out << "has_lastx " << (snap.has_lastx ? 1 : 0) << "\n";
  out << "lastx " << snap.lastx.edit_text(false, 1000) << "\n";
  out << "memory_set " << (snap.memory_set ? 1 : 0) << "\n";
  out << "memory " << snap.memory.edit_text(false, 1000) << "\n";
  out << "error " << (snap.error ? 1 : 0) << "\n";
  out << "error_text " << snap.error_text << "\n";
  out << "entry " << snap.entry << "\n";
  out << "stack " << snap.stack.size() << "\n";
  for (const Value& value : snap.stack) out << value.edit_text(false, 1000) << "\n";
  return out.str();
}

bool deserialize_rpn(const Engine& engine, const std::string& text, RpnSnapshot& snap) {
  snap = RpnSnapshot{};
  std::istringstream in(text);
  std::string line;
  if (!std::getline(in, line)) return false;
  if (!line.empty() && line.back() == '\r') line.pop_back();
  if (line != "# lunduke-calculator rpn 1") return false;
  int stack_n = -1;
  while (std::getline(in, line)) {
    if (!line.empty() && line.back() == '\r') line.pop_back();
    const auto split = line.find(' ');
    const std::string key = split == std::string::npos ? line : line.substr(0, split);
    const std::string value = split == std::string::npos ? std::string() : line.substr(split + 1);
    if (key == "filled") snap.filled = std::max(1, std::atoi(value.c_str()));
    else if (key == "lift") snap.lift_enabled = value != "0";
    else if (key == "entering") snap.entering = value != "0";
    else if (key == "used") snap.used = value != "0";
    else if (key == "has_lastx") snap.has_lastx = value != "0";
    else if (key == "lastx") snap.lastx = parse_saved_value(engine, value);
    else if (key == "memory_set") snap.memory_set = value != "0";
    else if (key == "memory") snap.memory = parse_saved_value(engine, value);
    else if (key == "error") snap.error = value != "0";
    else if (key == "error_text") snap.error_text = value;
    else if (key == "entry") snap.entry = value;
    else if (key == "stack") stack_n = std::atoi(value.c_str());
  }
  if (stack_n < 0) return false;
  snap.stack.clear();
  // Values were consumed with the header keys above; re-read the stack block.
  std::istringstream again(text);
  bool in_stack = false;
  while (std::getline(again, line)) {
    if (!line.empty() && line.back() == '\r') line.pop_back();
    if (!in_stack) {
      if (line.compare(0, 6, "stack ") == 0) in_stack = true;
      continue;
    }
    if (static_cast<int>(snap.stack.size()) >= stack_n) break;
    snap.stack.push_back(parse_saved_value(engine, line));
  }
  return true;
}

std::string serialize_prpn(const ProgRpnSnapshot& snap) {
  std::ostringstream out;
  out << "# lunduke-calculator prpn 1\n";
  out << "filled " << snap.filled << "\n";
  out << "lift " << (snap.lift_enabled ? 1 : 0) << "\n";
  out << "entering " << (snap.entering ? 1 : 0) << "\n";
  out << "used " << (snap.used ? 1 : 0) << "\n";
  out << "has_lastx " << (snap.has_lastx ? 1 : 0) << "\n";
  out << "lastx " << snap.lastx.edit_text(false, 1000) << "\n";
  out << "memory_set " << (snap.memory_set ? 1 : 0) << "\n";
  out << "memory " << snap.memory.edit_text(false, 1000) << "\n";
  out << "error " << (snap.error ? 1 : 0) << "\n";
  out << "error_text " << snap.error_text << "\n";
  out << "entry " << snap.entry << "\n";
  out << "bits " << snap.bits << "\n";
  out << "signed " << (snap.signed_mode ? 1 : 0) << "\n";
  out << "base " << snap.base << "\n";
  out << "stack " << snap.stack.size() << "\n";
  for (const Value& value : snap.stack) out << value.edit_text(false, 1000) << "\n";
  return out.str();
}

bool deserialize_prpn(const Engine& engine, const std::string& text, ProgRpnSnapshot& snap) {
  snap = ProgRpnSnapshot{};
  std::istringstream in(text);
  std::string line;
  if (!std::getline(in, line)) return false;
  if (!line.empty() && line.back() == '\r') line.pop_back();
  if (line != "# lunduke-calculator prpn 1") return false;
  int stack_n = -1;
  while (std::getline(in, line)) {
    if (!line.empty() && line.back() == '\r') line.pop_back();
    const auto split = line.find(' ');
    const std::string key = split == std::string::npos ? line : line.substr(0, split);
    const std::string value = split == std::string::npos ? std::string() : line.substr(split + 1);
    if (key == "filled") snap.filled = std::max(1, std::atoi(value.c_str()));
    else if (key == "lift") snap.lift_enabled = value != "0";
    else if (key == "entering") snap.entering = value != "0";
    else if (key == "used") snap.used = value != "0";
    else if (key == "has_lastx") snap.has_lastx = value != "0";
    else if (key == "lastx") snap.lastx = parse_saved_value(engine, value);
    else if (key == "memory_set") snap.memory_set = value != "0";
    else if (key == "memory") snap.memory = parse_saved_value(engine, value);
    else if (key == "error") snap.error = value != "0";
    else if (key == "error_text") snap.error_text = value;
    else if (key == "entry") snap.entry = value;
    else if (key == "bits") snap.bits = std::atoi(value.c_str());
    else if (key == "signed") snap.signed_mode = value != "0";
    else if (key == "base") snap.base = std::atoi(value.c_str());
    else if (key == "stack") stack_n = std::atoi(value.c_str());
  }
  if (stack_n < 0) return false;
  snap.stack.clear();
  std::istringstream again(text);
  bool in_stack = false;
  while (std::getline(again, line)) {
    if (!line.empty() && line.back() == '\r') line.pop_back();
    if (!in_stack) {
      if (line.compare(0, 6, "stack ") == 0) in_stack = true;
      continue;
    }
    if (static_cast<int>(snap.stack.size()) >= stack_n) break;
    snap.stack.push_back(parse_saved_value(engine, line));
  }
  return true;
}

void remove_session_file(const std::string& path) {
  if (path.empty()) return;
  if (Glib::file_test(path, Glib::FILE_TEST_EXISTS)) unlink(path.c_str());
}

std::string canon_tape_path(const std::string& path) {
  if (path.empty()) return path;
  std::string abs = path;
  try {
    abs = Glib::canonicalize_filename(path);
  } catch (const Glib::Error&) {
  }
  try {
    return std::filesystem::weakly_canonical(abs).string();
  } catch (const std::exception&) {
    return abs;
  }
}

// Follow a symlink so a save updates the target and leaves the link itself.
std::string write_tape_path(const std::string& path) {
  if (path.empty()) return path;
  try {
    if (std::filesystem::is_symlink(path)) {
      return std::filesystem::weakly_canonical(path).string();
    }
  } catch (const std::exception&) {
  }
  return path;
}

bool existing_unwritable(const std::string& path) {
  if (path.empty()) return false;
  const std::string dest = write_tape_path(path);
  struct stat st;
  if (stat(dest.c_str(), &st) != 0) return false;
  if (S_ISDIR(st.st_mode)) return true;
  return access(dest.c_str(), W_OK) != 0;
}

bool write_user_tape(const std::string& path, const std::string& text, bool skip_readonly) {
  if (path.empty()) return true;
  if (existing_unwritable(path)) return skip_readonly;
  Glib::file_set_contents(write_tape_path(path), text);
  return true;
}

bool same_tape_path(const std::string& a, const std::string& b) {
  if (a.empty() || b.empty()) return false;
  if (a == b) return true;
  return canon_tape_path(a) == canon_tape_path(b);
}

// Follow symlinks, then require a regular file so FIFOs and device nodes
// cannot hang Glib::file_get_contents.
bool regular_tape_file(const std::string& path) {
  if (path.empty()) return false;
  struct stat st;
  if (stat(path.c_str(), &st) != 0) return false;
  return S_ISREG(st.st_mode);
}

bool read_regular_file(const std::string& path, std::string& text) {
  if (!regular_tape_file(path)) return false;
  try {
    text = Glib::file_get_contents(path);
    return true;
  } catch (const Glib::Error&) {
    return false;
  }
}

bool parse_bits_literal(const std::string& literal, std::uint64_t& pattern, int& hold_bits) {
  std::string body = trim_copy(literal);
  if (body.size() >= 2 && body[0] == '0' && (body[1] == 'x' || body[1] == 'X')) body = body.substr(2);
  if (body.empty() || body.size() > 16) return false;
  pattern = 0;
  for (char c : body) {
    int v = -1;
    if (c >= '0' && c <= '9') v = c - '0';
    else if (c >= 'a' && c <= 'f') v = 10 + c - 'a';
    else if (c >= 'A' && c <= 'F') v = 10 + c - 'A';
    if (v < 0) return false;
    pattern = (pattern << 4) | static_cast<std::uint64_t>(v);
  }
  // Width follows the emitted hex, not the numeric magnitude. Float Inspector
  // and Bitfield Editor pad to 8 nibbles (float32 / DWORD) or 16 (float64 /
  // QWORD), so 0x00000080 is a 32-bit word and must not stay a signed BYTE.
  const int digits = static_cast<int>(body.size());
  int from_digits = 8;
  if (digits > 2) from_digits = 16;
  if (digits > 4) from_digits = 32;
  if (digits > 8) from_digits = 64;
  int from_value = 8;
  if (pattern > 0xffULL) from_value = 16;
  if (pattern > 0xffffULL) from_value = 32;
  if (pattern > 0xffffffffULL) from_value = 64;
  hold_bits = std::max(from_digits, from_value);
  return true;
}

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
  if (const char* theme = std::getenv("LUNDUKE_CALC_THEME")) {
    const std::string name(theme);
    if (name == "1" || name == "braun" || name == "Braun") settings_.theme = 1;
    else if (name == "2" || name == "amber" || name == "Amber") settings_.theme = 2;
    else settings_.theme = 0;
  }
  apply_theme();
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
  // The face's own minimum is narrower than this. 480 is the fresh width
  // with the tape hidden, so the window is allowed to sit there.
  set_size_request(420, 480);
  sync_min_size();

  build_menu_shell();
  if (std::getenv("LUNDUKE_CALC_TIMING")) std::cerr << "after_menu_ms=" << (g_get_monotonic_time() - started_us_) / 1000.0 << "\n";

  entry_.set_placeholder_text("Type a calculation and press Enter");
  entry_.get_style_context()->add_class("lcd-input");
  entry_.set_width_chars(4);
  entry_.set_hexpand(true);
  entry_.set_vexpand(false);
  entry_.set_size_request(-1, 1);
  entry_.set_has_frame(false);
  lcd_.set_hexpand(true);
  lcd_.set_vexpand(false);
  display_.add(lcd_);
  display_.add_overlay(entry_);
  display_.set_hexpand(true);
  display_.set_vexpand(false);
  // Same inset as the keypad, so the glass lines up with the keys.
  display_.set_margin_start(6);
  display_.set_margin_end(6);
  display_.set_margin_top(2);

  ensure_pad(0);
  if (std::getenv("LUNDUKE_CALC_TIMING")) std::cerr << "after_pad_ms=" << (g_get_monotonic_time() - started_us_) / 1000.0 << "\n";
  stack_.set_hexpand(true);
  stack_.set_vexpand(true);
  stack_.set_hhomogeneous(false);
  stack_.set_vhomogeneous(false);

  keypad_row_.pack_start(stack_, Gtk::PACK_EXPAND_WIDGET);
  right_.pack_start(display_, Gtk::PACK_SHRINK);
  right_.pack_start(keypad_row_, Gtk::PACK_EXPAND_WIDGET);
  keypad_row_.set_vexpand(true);
  keypad_row_.set_valign(Gtk::ALIGN_FILL);
  right_.set_hexpand(true);

  auto* first_page = Gtk::manage(new Gtk::Box(Gtk::ORIENTATION_VERTICAL));
  first_page->pack_start(tape_view_, Gtk::PACK_EXPAND_WIDGET);
  tape_pages_.push_back(first_page);
  notebook_.append_page(*first_page, docs_[0].title);
  notebook_.set_show_tabs(false);
  notebook_.set_show_border(false);
  attach_loaded_tapes();
  switch_page_conn_ = notebook_.signal_switch_page().connect([this](Gtk::Widget*, guint page) {
    if (destroying_ || updating_) return;
    switch_doc(static_cast<int>(page));
  });
  paned_.pack1(right_, true, true);
  paned_.pack2(notebook_, true, true);
  paned_.set_position(settings_.paned_basic);
  paned_.set_wide_handle(false);
  paned_.add_events(Gdk::BUTTON_PRESS_MASK | Gdk::BUTTON_RELEASE_MASK);
  auto paned_child_event = [this](GdkEventButton* event) {
    if (!event) return false;
    GtkWidget* widget = gtk_get_event_widget(reinterpret_cast<GdkEvent*>(event));
    GtkWidget* paned = GTK_WIDGET(paned_.gobj());
    return widget && widget != paned && gtk_widget_is_ancestor(widget, paned);
  };
  paned_.signal_button_press_event().connect(
      [this, paned_child_event](GdkEventButton* event) {
        // A press that landed on the tape or the face is not a divider drag.
        if (paned_child_event(event)) return false;
        paned_dragging_ = true;
        return false;
      },
      false);
  auto clear_paned_drag = [this](GdkEventButton*) {
    paned_dragging_ = false;
    return false;
  };
  paned_.signal_button_release_event().connect(clear_paned_drag, false);
  // Release can land outside the paned, including on a child that took the press.
  signal_button_release_event().connect(clear_paned_drag, false);
  signal_grab_broken_event().connect(
      [this](GdkEventGrabBroken*) {
        paned_dragging_ = false;
        return false;
      },
      false);
  paned_.property_position().signal_changed().connect([this] {
    if (updating_) return;
    const int pos = paned_.get_position();
    if (pos < 120) return;
    int width = get_allocated_width();
    if (width < 400) width = settings_.width;
    int tape_w = width - pos;
    // GtkPaned gives leftover pixels to the tape when the window grows.
    // That is not a divider drag, so keep the width the user last chose.
    if (!paned_dragging_) return;
    if (paned_seen_width_ > 0 && std::abs(width - paned_seen_width_) > 2) {
      paned_seen_width_ = width;
      return;
    }
    paned_seen_width_ = width;
    // Animation and an unfinished resize clamp the splitter. Do not save that
    // squeeze; the tape keeps the width the user last chose, at least 240 px.
    if (tape_animating_ || width + 2 < settings_.width) return;
    if (tape_w < 240) return;
    remember_tape_split(settings_, tape_w);
  });
  signal_size_allocate().connect_notify([this](Gtk::Allocation&) {
    if (tape_animating_) settle_tape_resize(false);
    else {
      const int allocated = get_allocated_width();
      if (allocated >= 400) tape_goal_w_ = allocated;
    }
    if (settings_.show_tape) fit_paned();
  });

  status_.set_xalign(0);
  status_.set_ellipsize(Pango::ELLIPSIZE_END);
  status_.set_hexpand(true);
  // Keep a long status from widening the window. The full text stays on hover.
  status_.set_width_chars(1);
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
  root_.pack_start(paned_, Gtk::PACK_EXPAND_WIDGET);
  root_.pack_start(status_frame_, Gtk::PACK_SHRINK);
  add(root_);

  tape_view_.bind(&tape(), &settings_);
  if (active_doc_ != 0) {
    updating_ = true;
    notebook_.set_current_page(active_doc_);
    reparent_tape();
    tape_view_.bind(&tape(), &settings_);
    updating_ = false;
  }
  load_rpn();
  load_prpn();
  wire();
  if (!pending_open_path_.empty()) open_tape_path(pending_open_path_, true);
  if (settings_.faceplate == 0) set_face(0);
  tape_view_.refresh();

  signal_map().connect_notify([this] {
    if (std::getenv("LUNDUKE_CALC_TIMING")) {
      std::cerr << "map_enter_ms=" << (g_get_monotonic_time() - started_us_) / 1000.0 << "\n";
    }
    resize(settings_.width, settings_.height);
    move(0, 0);
    {
      int w = settings_.width;
      int h = settings_.height;
      clamp_to_workarea(w, h, true);
      if (w != settings_.width || h != settings_.height) {
        settings_.width = w;
        settings_.height = h;
        layout_width_ = w;
        resize(w, h);
        if (get_window()) get_window()->resize(w, h);
      }
      tape_goal_w_ = settings_.width;
    }
    fit_paned();
    arm_frame_clamp();
    if (settings_.faceplate != 0) set_face(settings_.faceplate);
    if (const char* word = std::getenv("LUNDUKE_CALC_WORD")) {
      const int bits = std::atoi(word);
      if (bits == 8 || bits == 16 || bits == 32 || bits == 64) settings_.word_bits = bits;
    }
    if (const char* bits = std::getenv("LUNDUKE_CALC_BITS")) {
      settings_.show_bits = bits[0] != '0';
    }
    if (in_prog_face()) {
      ensure_programmer();
      if (prog_) {
        prog_->set_width(settings_.word_bits);
        prog_->set_show_bits(settings_.show_bits);
      }
    }
    sync_min_size();
    if (const char* tool = std::getenv("LUNDUKE_CALC_TOOL")) {
      if (std::string(tool) == "float" || std::string(tool) == "ascii" || std::string(tool) == "fields" ||
          std::string(tool) == "field") {
        open_tool(tool);
      }
    }
    if (const char* tape = std::getenv("LUNDUKE_CALC_TAPE")) {
      set_show_tape(tape[0] != '0');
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
      if (const char* popup = std::getenv("LUNDUKE_CALC_POPUP")) {
        Gtk::Menu* menu = nullptr;
        Gtk::MenuItem* item = nullptr;
        const std::string which(popup);
        if (which == "view") {
          menu = view_menu_;
          item = view_item_;
        } else if (which == "mode") {
          menu = mode_menu_;
          item = mode_item_;
        } else if (which == "tools") {
          menu = tools_item_ ? tools_item_->get_submenu() : nullptr;
          item = tools_item_;
        }
        if (menu && item) {
          if (popup_timeout_conn_.connected()) popup_timeout_conn_.disconnect();
          popup_timeout_conn_ = Glib::signal_timeout().connect(
              [this, menu, item] {
                if (destroying_) return false;
                menu->popup_at_widget(item, Gdk::GRAVITY_SOUTH_WEST, Gdk::GRAVITY_NORTH_WEST, nullptr);
                return false;
              },
              1200);
        }
      }
      if (const char* extra = std::getenv("LUNDUKE_CALC_TAPE2")) {
        std::string text;
        if (read_regular_file(extra, text)) {
          new_tape_tab();
          tape().deserialize(text);
          recalc();
        }
      }
      if (std::getenv("LUNDUKE_CALC_PASTE_PROMPT")) {
        offer_column_paste({"12.50", "4.25", "18.00"});
      }
      if (const char* typed = std::getenv("LUNDUKE_CALC_COMMIT")) {
        if (entry_.get_text().empty()) entry_.set_text(sanitize_utf8(typed));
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
    else if (std::string(face) == "rpn") set_face(3);
    else if (std::string(face) == "prog-rpn" || std::string(face) == "programmer-rpn") set_face(4);
    else set_face(0);
  }
  if (const char* typed = std::getenv("LUNDUKE_CALC_ENTRY")) {
    entry_.set_text(sanitize_utf8(typed));
  }
  apply_tape_visibility();
  if (std::getenv("LUNDUKE_CALC_SHOW") || self_test_) {
    std::cerr << "tape_visible=" << (settings_.show_tape ? "1" : "0") << "\n";
    dump_session();
  }
  if (std::getenv("LUNDUKE_CALC_TIMING")) {
    std::cerr << "after_window_ms=" << (g_get_monotonic_time() - started_us_) / 1000.0 << "\n";
  }
}

MainWindow::~MainWindow() {
  destroying_ = true;
  if (switch_page_conn_.connected()) switch_page_conn_.disconnect();
  if (busy_timeout_conn_.connected()) busy_timeout_conn_.disconnect();
  if (tape_resize_conn_.connected()) tape_resize_conn_.disconnect();
  if (tape_settle_conn_.connected()) tape_settle_conn_.disconnect();
  if (frame_clamp_conn_.connected()) frame_clamp_conn_.disconnect();
  if (popup_timeout_conn_.connected()) popup_timeout_conn_.disconnect();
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
  file_menu->append(*item("_Save", [this] {
    if (!doc().path.empty() && existing_unwritable(doc().path)) {
      save_tape();
      set_status("Tape is read-only");
      return;
    }
    if (save_tape()) set_status("Tape saved");
    else set_status(save_error_.empty() ? "Could not save tape" : "Could not save tape: " + save_error_);
  }, GDK_KEY_s));
  file_menu->append(*item("Save _As…", [this] { save_tape_as(); }));
  file_menu->append(*item("_Close Tape", [this] { close_tape_tab(); }, GDK_KEY_w));
  tapes_menu_ = Gtk::manage(new Gtk::Menu());
  auto* tapes_item = Gtk::manage(new Gtk::MenuItem("_Tapes", true));
  tapes_item->set_submenu(*tapes_menu_);
  file_menu->append(*tapes_item);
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
  mi_undo_->signal_activate().connect([this] {
    if (in_prog_rpn()) {
      undo_prpn();
      return;
    }
    if (in_rpn()) {
      undo_rpn();
      return;
    }
    undo_tape();
  });
  mi_undo_->add_accelerator("activate", accel_, GDK_KEY_z, Gdk::CONTROL_MASK, Gtk::ACCEL_VISIBLE);
  edit_menu->append(*mi_undo_);
  mi_redo_ = Gtk::manage(new Gtk::MenuItem("_Redo", true));
  mi_redo_->signal_activate().connect([this] {
    if (in_prog_rpn()) {
      redo_prpn();
      return;
    }
    if (in_rpn()) {
      redo_rpn();
      return;
    }
    redo_tape();
  });
  mi_redo_->add_accelerator("activate", accel_, GDK_KEY_z, Gdk::CONTROL_MASK | Gdk::SHIFT_MASK,
                            Gtk::ACCEL_VISIBLE);
  mi_redo_->add_accelerator("activate", accel_, GDK_KEY_y, Gdk::CONTROL_MASK, Gtk::ACCEL_VISIBLE);
  edit_menu->append(*mi_redo_);
  update_history_menu();
  edit_menu->append(*item("_Paste", [this] { paste_clipboard(); }, GDK_KEY_v));
  edit_menu->append(*item("Clear _Tape", [this] { clear_tape(); }));
  edit_menu->append(*item("Clear _Entry", [this] {
    if (in_prog_rpn()) {
      prpn_command("prpn-clx");
      return;
    }
    if (in_rpn()) {
      rpn_command("rpn-clx");
      return;
    }
    cancel_edit();
    entry_.set_text("");
  }));
  edit_menu->append(*item("_Delete Last Line", [this] {
    if (!tape().lines.empty()) {
      push_undo();
      tape().remove_line(static_cast<int>(tape().lines.size()) - 1);
      recalc();
      save_tape();
    }
  }));
  edit_menu->append(*Gtk::manage(new Gtk::SeparatorMenuItem()));
  mi_stop_ = Gtk::manage(new Gtk::MenuItem("_Stop", true));
  mi_stop_->signal_activate().connect([this] { stop_calc(); });
  mi_stop_->set_sensitive(false);
  edit_menu->append(*mi_stop_);
  edit_menu->append(*Gtk::manage(new Gtk::SeparatorMenuItem()));
  edit_menu->append(*item("P_references…", [this] { show_preferences(); }));
  auto* edit = Gtk::manage(new Gtk::MenuItem("_Edit", true));
  edit->set_submenu(*edit_menu);

  view_menu_ = Gtk::manage(new Gtk::Menu());
  mi_fraction_ = Gtk::manage(new Gtk::CheckMenuItem("Show _Fractions", true));
  mi_fraction_->set_active(settings_.fraction);
  mi_fraction_->signal_toggled().connect([this] {
    if (updating_) return;
    settings_.fraction = mi_fraction_->get_active();
    refresh_preview();
    tape_view_.refresh();
    settings_.save();
  });
  mi_degrees_ = Gtk::manage(new Gtk::CheckMenuItem("_Degrees", true));
  mi_degrees_->set_active(settings_.degrees);
    mi_degrees_->signal_toggled().connect([this] {
    if (updating_) return;
    settings_.degrees = mi_degrees_->get_active();
    recalc();
    refresh_preview();
    settings_.save();
    if (in_rpn()) refresh_rpn();
    if (in_prog_rpn()) refresh_prpn();
  });
  view_menu_->append(*mi_fraction_);
  view_menu_->append(*mi_degrees_);
  view_menu_->append(*Gtk::manage(new Gtk::SeparatorMenuItem()));
  mi_tape_ = Gtk::manage(new Gtk::CheckMenuItem("Paper _Tape", true));
  mi_tape_->set_active(settings_.show_tape);
  mi_tape_->signal_toggled().connect([this] {
    if (updating_) return;
    set_show_tape(mi_tape_->get_active());
  });
  mi_tape_->add_accelerator("activate", accel_, GDK_KEY_t, Gdk::CONTROL_MASK, Gtk::ACCEL_VISIBLE);
  view_menu_->append(*mi_tape_);
  view_menu_->append(*Gtk::manage(new Gtk::SeparatorMenuItem()));
  auto* face_menu = Gtk::manage(new Gtk::Menu());
  Gtk::RadioMenuItem::Group theme_group;
  auto theme_item = [&](const char* label, int theme) {
    auto* menu_item = Gtk::manage(new Gtk::RadioMenuItem(theme_group, label, true));
    menu_item->signal_toggled().connect([this, menu_item, theme] {
      if (!updating_ && menu_item->get_active()) set_theme_choice(theme);
    });
    face_menu->append(*menu_item);
    return menu_item;
  };
  mi_theme_classic_ = theme_item("Classic Dark (HP-48GX)", 0);
  mi_theme_braun_ = theme_item("Braun Light", 1);
  mi_theme_amber_ = theme_item("Backlit Amber", 2);
  auto* face_item_menu = Gtk::manage(new Gtk::MenuItem("_Faceplate", true));
  face_item_menu->set_submenu(*face_menu);
  view_menu_->append(*face_item_menu);
  view_item_ = Gtk::manage(new Gtk::MenuItem("_View", true));
  view_item_->set_submenu(*view_menu_);

  mode_menu_ = Gtk::manage(new Gtk::Menu());
  Gtk::RadioMenuItem::Group face_group;
  auto face_item = [&](const char* label, int face, guint key) {
    auto* menu_item = Gtk::manage(new Gtk::RadioMenuItem(face_group, label, true));
    menu_item->signal_toggled().connect([this, menu_item, face] {
      if (!updating_ && menu_item->get_active()) set_face(face);
    });
    menu_item->add_accelerator("activate", accel_, key, Gdk::CONTROL_MASK, Gtk::ACCEL_VISIBLE);
    mode_menu_->append(*menu_item);
    return menu_item;
  };
  mi_basic_ = face_item("_Basic", 0, GDK_KEY_1);
  mi_sci_ = face_item("_Scientific", 1, GDK_KEY_2);
  mi_prog_ = face_item("_Programmer", 2, GDK_KEY_3);
  mi_rpn_ = face_item("_RPN", 3, GDK_KEY_4);
  mi_prpn_ = face_item("Programmer R_PN", 4, GDK_KEY_5);
  mode_rpn_sep_ = Gtk::manage(new Gtk::SeparatorMenuItem());
  mode_menu_->append(*mode_rpn_sep_);
  mi_rpn_unl_ = Gtk::manage(new Gtk::CheckMenuItem("_Unlimited Stack", true));
  mi_rpn_unl_->set_active(settings_.rpn_unlimited);
  mi_rpn_unl_->signal_toggled().connect([this] {
    if (!updating_) set_rpn_unlimited(mi_rpn_unl_->get_active());
  });
  mode_menu_->append(*mi_rpn_unl_);
  Gtk::RadioMenuItem::Group rpn_fmt_group;
  auto rpn_fmt = [&](const char* label, int format) {
    auto* menu_item = Gtk::manage(new Gtk::RadioMenuItem(rpn_fmt_group, label, true));
    menu_item->signal_toggled().connect([this, menu_item, format] {
      if (!updating_ && menu_item->get_active()) set_rpn_format(format);
    });
    mode_menu_->append(*menu_item);
    return menu_item;
  };
  mi_rpn_norm_ = rpn_fmt("_Normal", 0);
  mi_rpn_fix_ = rpn_fmt("_FIX", 1);
  mi_rpn_sci_ = rpn_fmt("_SCI", 2);
  mi_rpn_eng_ = rpn_fmt("_ENG", 3);
  mode_base_sep_ = Gtk::manage(new Gtk::SeparatorMenuItem());
  mode_menu_->append(*mode_base_sep_);

  Gtk::RadioMenuItem::Group base_group;
  auto base_item = [&](const char* label, int base, guint key) {
    auto* menu_item = Gtk::manage(new Gtk::RadioMenuItem(base_group, label, true));
    menu_item->signal_toggled().connect([this, menu_item, base] {
      if (!updating_ && menu_item->get_active()) set_prog_base(base);
    });
    menu_item->add_accelerator("activate", accel_, key, Gdk::ModifierType(0), Gtk::ACCEL_VISIBLE);
    mode_menu_->append(*menu_item);
    return menu_item;
  };
  mi_hex_ = base_item("_Hex", 16, GDK_KEY_F5);
  mi_dec_ = base_item("_Decimal", 10, GDK_KEY_F6);
  mi_oct_ = base_item("_Octal", 8, GDK_KEY_F7);
  mi_bin_ = base_item("Bi_nary", 2, GDK_KEY_F8);
  mode_width_sep_ = Gtk::manage(new Gtk::SeparatorMenuItem());
  mode_menu_->append(*mode_width_sep_);

  Gtk::RadioMenuItem::Group width_group;
  auto width_item = [&](const char* label, int bits, guint key) {
    auto* menu_item = Gtk::manage(new Gtk::RadioMenuItem(width_group, label, true));
    menu_item->signal_toggled().connect([this, menu_item, bits] {
      if (!updating_ && menu_item->get_active()) set_prog_width(bits);
    });
    menu_item->add_accelerator("activate", accel_, key, Gdk::ModifierType(0), Gtk::ACCEL_VISIBLE);
    mode_menu_->append(*menu_item);
    return menu_item;
  };
  mi_byte_ = width_item("B_yte", 8, GDK_KEY_F9);
  mi_word_ = width_item("_Word", 16, GDK_KEY_F10);
  mi_dword_ = width_item("D_WORD", 32, GDK_KEY_F11);
  mi_qword_ = width_item("_QWORD", 64, GDK_KEY_F12);
  mode_sign_sep_ = Gtk::manage(new Gtk::SeparatorMenuItem());
  mode_menu_->append(*mode_sign_sep_);
  Gtk::RadioMenuItem::Group sign_group;
  mi_unsigned_ = Gtk::manage(new Gtk::RadioMenuItem(sign_group, "_Unsigned", true));
  mi_unsigned_->signal_toggled().connect([this] {
    if (!updating_ && mi_unsigned_->get_active()) set_prog_signed(false);
  });
  mode_menu_->append(*mi_unsigned_);
  mi_signed_ = Gtk::manage(new Gtk::RadioMenuItem(sign_group, "_Signed", true));
  mi_signed_->signal_toggled().connect([this] {
    if (!updating_ && mi_signed_->get_active()) set_prog_signed(true);
  });
  mode_menu_->append(*mi_signed_);
  mode_item_ = Gtk::manage(new Gtk::MenuItem("_Mode", true));
  mode_item_->set_submenu(*mode_menu_);

  auto* tools_menu = Gtk::manage(new Gtk::Menu());
  auto tool_item = [&](const char* label, const char* id, guint key) {
    auto* menu_item = Gtk::manage(new Gtk::MenuItem(label, true));
    menu_item->signal_activate().connect([this, id] { open_tool(id); });
    menu_item->add_accelerator("activate", accel_, key, Gdk::CONTROL_MASK | Gdk::SHIFT_MASK, Gtk::ACCEL_VISIBLE);
    tools_menu->append(*menu_item);
    return menu_item;
  };
  mi_float_ = tool_item("_Float Inspector…", "float", GDK_KEY_F);
  mi_ascii_ = tool_item("_Character Table…", "ascii", GDK_KEY_A);
  mi_fields_ = tool_item("_Bitfield Editor…", "fields", GDK_KEY_E);
  tools_item_ = Gtk::manage(new Gtk::MenuItem("_Tools", true));
  tools_item_->set_submenu(*tools_menu);

  auto* help_menu = Gtk::manage(new Gtk::Menu());
  auto* examples = Gtk::manage(new Gtk::MenuItem("_Examples", true));
  examples->signal_activate().connect([this] { show_examples(); });
  auto* about = Gtk::manage(new Gtk::MenuItem("_About", true));
  about->add_accelerator("activate", accel_, GDK_KEY_F1, Gdk::ModifierType(0), Gtk::ACCEL_VISIBLE);
  about->signal_activate().connect([this] { show_about(); });
  auto* whats_new = Gtk::manage(new Gtk::MenuItem("_What's New", true));
  whats_new->signal_activate().connect([this] { show_whats_new(); });
  auto* shortcuts = Gtk::manage(new Gtk::MenuItem("_Keyboard Shortcuts", true));
  shortcuts->signal_activate().connect([this] { show_shortcuts(); });
  help_menu->append(*examples);
  help_menu->append(*shortcuts);
  help_menu->append(*whats_new);
  help_menu->append(*about);
  auto* help = Gtk::manage(new Gtk::MenuItem("_Help", true));
  help->set_submenu(*help_menu);

  menu_.append(*file);
  menu_.append(*edit);
  menu_.append(*view_item_);
  menu_.append(*mode_item_);
  menu_.append(*tools_item_);
  menu_.append(*help);
  menu_.show_all();
  sync_mode_menu();
  rebuild_tapes_menu();
}

void MainWindow::stop_calc() {
  if (!busy_ && !calc_pending_) return;
  worker_.cancel();
  ++generation_;
  calc_pending_ = false;
  show_busy(false);
  set_status("Stopped");
}

void MainWindow::rebuild_tapes_menu() {
  if (!tapes_menu_) return;
  for (Gtk::Widget* child : tapes_menu_->get_children()) tapes_menu_->remove(*child);
  Gtk::RadioMenuItem::Group group;
  updating_ = true;
  for (int i = 0; i < static_cast<int>(docs_.size()); ++i) {
    const std::string title = docs_[static_cast<std::size_t>(i)].title.empty()
                                  ? "Tape"
                                  : docs_[static_cast<std::size_t>(i)].title;
    auto* item = Gtk::manage(new Gtk::RadioMenuItem(group, title));
    if (i == active_doc_) item->set_active(true);
    item->signal_toggled().connect([this, i, item] {
      if (updating_ || !item->get_active()) return;
      switch_doc(i);
    });
    tapes_menu_->append(*item);
  }
  updating_ = false;
  tapes_menu_->show_all();
}

void MainWindow::wire() {
  entry_.signal_changed().connect([this] {
    if (updating_) return;
    if (editing_ >= 0) {
      tape().set_line(editing_, entry_.get_text());
      stamp_line_mode(tape().lines[static_cast<std::size_t>(editing_)]);
      recalc_from(editing_);
    }
    refresh_preview();
    sync_lcd_caret();
  });
  entry_.signal_activate().connect([this] { commit_entry(); });
  entry_.signal_focus_in_event().connect([this](GdkEventFocus*) {
    lcd_.set_focused(true);
    return false;
  });
  entry_.signal_focus_out_event().connect([this](GdkEventFocus*) {
    lcd_.set_focused(false);
    return false;
  });
  entry_.signal_key_release_event().connect([this](GdkEventKey*) {
    continue_typed_ans();
    sync_lcd_caret();
    return false;
  });
  entry_.signal_button_release_event().connect([this](GdkEventButton*) {
    sync_lcd_caret();
    return false;
  });
  g_signal_connect(entry_.gobj(), "paste-clipboard", G_CALLBACK(paste_thunk), this);
  entry_.signal_key_press_event().connect([this](GdkEventKey* event) {
    if (basic_pad_) basic_pad_->flash_key(event->keyval);
    if (sci_pad_) sci_pad_->flash_key(event->keyval);
    if (prog_pad_) prog_pad_->flash_key(event->keyval);
    if (event->keyval == GDK_KEY_Escape) {
      if (busy_ || calc_pending_) {
        stop_calc();
        return true;
      }
      if (editing_ >= 0 && !tape().lines[static_cast<std::size_t>(editing_)].suggestion.empty()) {
        accept_suggestion(editing_);
        return true;
      }
      if (editing_ >= 0) cancel_edit();
      else entry_.set_text("");
      continue_ans_ = false;
      return true;
    }
    if (event->keyval == GDK_KEY_Tab && editing_ >= 0 &&
        !tape().lines[static_cast<std::size_t>(editing_)].suggestion.empty()) {
      accept_suggestion(editing_);
      return true;
    }
    if (event->keyval == GDK_KEY_Up && !tape().lines.empty()) {
      if (in_stack()) return true;
      if (editing_ < 0) {
        if (!entry_.get_text().empty()) return false;
        begin_edit(static_cast<int>(tape().lines.size()) - 1);
        return true;
      }
      if (editing_ > 0) begin_edit(editing_ - 1);
      return true;
    }
    if (event->keyval == GDK_KEY_Down && editing_ >= 0) {
      if (in_stack()) return true;
      if (editing_ + 1 < static_cast<int>(tape().lines.size())) begin_edit(editing_ + 1);
      return true;
    }
    if (event->keyval == GDK_KEY_F2 && !tape().lines.empty()) {
      if (in_stack()) return true;
      begin_edit(0);
      return true;
    }
    if (event->keyval == GDK_KEY_Home && (event->state & GDK_CONTROL_MASK) && !tape().lines.empty()) {
      if (in_stack()) return true;
      begin_edit(0);
      return true;
    }
    const bool typed_op = event->keyval == GDK_KEY_plus || event->keyval == GDK_KEY_minus ||
                          event->keyval == GDK_KEY_asterisk || event->keyval == GDK_KEY_slash ||
                          event->keyval == GDK_KEY_KP_Add || event->keyval == GDK_KEY_KP_Subtract ||
                          event->keyval == GDK_KEY_KP_Multiply || event->keyval == GDK_KEY_KP_Divide ||
                          event->keyval == GDK_KEY_asciicircum;
    if (typed_op && continue_from_ans()) {
      const char* op = "+";
      if (event->keyval == GDK_KEY_minus || event->keyval == GDK_KEY_KP_Subtract) op = "-";
      else if (event->keyval == GDK_KEY_asterisk || event->keyval == GDK_KEY_KP_Multiply) op = "*";
      else if (event->keyval == GDK_KEY_slash || event->keyval == GDK_KEY_KP_Divide) op = "/";
      else if (event->keyval == GDK_KEY_asciicircum) op = "^";
      entry_.set_text(std::string("ans ") + op);
      entry_.set_position(static_cast<int>(entry_.get_text().size()));
      continue_ans_ = false;
      return true;
    }
    // Keep continue_ans_ while the typed text can still become AND, <<, or a
    // matching word operator. HEX digits such as A stay ordinary until then.
    if (continue_ans_ && event->keyval != GDK_KEY_Shift_L && event->keyval != GDK_KEY_Shift_R &&
        event->keyval != GDK_KEY_Control_L && event->keyval != GDK_KEY_Control_R &&
        event->keyval != GDK_KEY_Alt_L && event->keyval != GDK_KEY_Alt_R) {
      const std::string sofar = entry_.get_text().raw();
      if (!sofar.empty() && !ans_operator_prefix(sofar)) continue_ans_ = false;
    }
    return false;
  });

  tape_view_.signal_edit_line.connect([this](int index) {
    if (in_stack()) return;
    begin_edit(index);
  });
  tape_view_.signal_copy.connect([this](const Glib::ustring& text) {
    Gtk::Clipboard::get()->set_text(text);
    set_status("Copied " + text.substr(0, std::min<Glib::ustring::size_type>(text.size(), 48)));
  });
  tape_view_.signal_scrub.connect([this](int index, const Glib::ustring& text) {
    if (in_stack()) return;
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
    std::string text;
    if (read_regular_file(tape_path(), text)) docs_[0].tape.deserialize(text);
    else docs_[0].tape.clear();
  }
  if (!demo && Glib::file_test(session_rpn_file(0), Glib::FILE_TEST_EXISTS)) {
    std::string text;
    if (read_regular_file(session_rpn_file(0), text) && deserialize_rpn(engine_, text, docs_[0].rpn)) {
      docs_[0].have_rpn = true;
    }
  }
  if (!demo && Glib::file_test(session_prpn_file(0), Glib::FILE_TEST_EXISTS)) {
    std::string text;
    if (read_regular_file(session_prpn_file(0), text) && deserialize_prpn(engine_, text, docs_[0].prpn)) {
      docs_[0].have_prpn = true;
    }
  }
  if (const char* open_path = std::getenv("LUNDUKE_CALC_OPEN")) {
    pending_open_path_ = open_path;
  }
  if (!demo) {
    int count = 1;
    int active = 0;
    const bool have_manifest = Glib::file_test(session_manifest_path(), Glib::FILE_TEST_EXISTS);
    if (have_manifest) {
      Glib::KeyFile file;
      try {
        if (file.load_from_file(session_manifest_path(), Glib::KEY_FILE_NONE)) {
          if (file.has_key("session", "count")) count = file.get_integer("session", "count");
          if (file.has_key("session", "active")) active = file.get_integer("session", "active");
          if (file.has_key("session", "faceplate")) {
            const int face = file.get_integer("session", "faceplate");
            if (face >= 0 && face <= 4) settings_.faceplate = face;
          }
          if (file.has_key("session", "title0")) docs_[0].title = file.get_string("session", "title0");
          if (file.has_key("session", "path0")) docs_[0].path = file.get_string("session", "path0");
        }
      } catch (const Glib::Error&) {
        count = 1;
        active = 0;
      }
    } else {
      // Older sessions wrote extra tapes as tape-2.tape, tape-3.tape, …
      // without a manifest. Restore a contiguous run of those files.
      for (int i = 1; i < 64; ++i) {
        if (!Glib::file_test(session_tape_file(i), Glib::FILE_TEST_EXISTS)) break;
        count = i + 1;
      }
    }
    if (count < 1) count = 1;
    if (count > 64) count = 64;
    for (int i = 1; i < count; ++i) {
      TapeDoc extra;
      extra.title = "Tape " + std::to_string(i + 1);
      if (have_manifest) {
        Glib::KeyFile file;
        try {
          if (file.load_from_file(session_manifest_path(), Glib::KEY_FILE_NONE)) {
            const std::string title_key = "title" + std::to_string(i);
            const std::string path_key = "path" + std::to_string(i);
            if (file.has_key("session", title_key)) extra.title = file.get_string("session", title_key);
            if (file.has_key("session", path_key)) extra.path = file.get_string("session", path_key);
          }
        } catch (const Glib::Error&) {
        }
      }
      const std::string tape_file = session_tape_file(i);
      if (Glib::file_test(tape_file, Glib::FILE_TEST_EXISTS)) {
        std::string text;
        if (read_regular_file(tape_file, text)) extra.tape.deserialize(text);
        else extra.tape.clear();
      } else if (!extra.path.empty() && Glib::file_test(extra.path, Glib::FILE_TEST_EXISTS)) {
        std::string text;
        if (read_regular_file(extra.path, text)) extra.tape.deserialize(text);
        else extra.tape.clear();
      }
      if (Glib::file_test(session_rpn_file(i), Glib::FILE_TEST_EXISTS)) {
        std::string text;
        if (read_regular_file(session_rpn_file(i), text) && deserialize_rpn(engine_, text, extra.rpn)) {
          extra.have_rpn = true;
        }
      }
      if (Glib::file_test(session_prpn_file(i), Glib::FILE_TEST_EXISTS)) {
        std::string text;
        if (read_regular_file(session_prpn_file(i), text) && deserialize_prpn(engine_, text, extra.prpn)) {
          extra.have_prpn = true;
        }
      }
      docs_.push_back(std::move(extra));
    }
    if (active < 0 || active >= static_cast<int>(docs_.size())) active = 0;
    active_doc_ = active;
  }
  if (demo) {
    docs_[0].tape.clear();
    docs_[0].have_rpn = false;
    docs_[0].have_prpn = false;
    active_doc_ = 0;
    const char* lines[] = {
        "rent = 1450", "rent * 12", "0.1 + 0.2", "1/3 + 1/6",
        "5 ft 11 in in cm", "3h 40m + 2h 35m", "15% of 84.20", "84.20 + 15%",
        "2^10", "100 km/h in mph"};
    for (const char* line : lines) docs_[0].tape.add_line(line);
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
  request.input_bases.reserve(tape().lines.size());
  request.programmer_lines.reserve(tape().lines.size());
  request.word_bits_lines.reserve(tape().lines.size());
  request.word_signed_lines.reserve(tape().lines.size());
  request.rpn_lines.reserve(tape().lines.size());
  request.rpn_results.reserve(tape().lines.size());
  request.rpn_errors.reserve(tape().lines.size());
  for (const TapeLine& line : tape().lines) {
    request.inputs.push_back(line.input);
    request.input_bases.push_back(line.input_base);
    request.programmer_lines.push_back(line.programmer ? 1 : 0);
    request.word_bits_lines.push_back(line.word_bits);
    request.word_signed_lines.push_back(line.word_signed ? 1 : 0);
    request.rpn_lines.push_back(line.rpn || line.kind == LineKind::Rpn ? 1 : 0);
    request.rpn_results.push_back(line.result);
    request.rpn_errors.push_back(line.error);
  }
  request.opt = preview_options();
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
    if (busy_timeout_conn_.connected()) busy_timeout_conn_.disconnect();
    busy_timeout_conn_ = Glib::signal_timeout().connect(
        [this, gen] {
          if (destroying_) return false;
          if (calc_pending_ && gen == generation_) show_busy(true);
          return false;
        },
        80);
  }
  worker_.submit(std::move(request));
}

void MainWindow::show_busy(bool on) {
  if (!on && busy_timeout_conn_.connected()) busy_timeout_conn_.disconnect();
  busy_ = on;
  if (mi_stop_) mi_stop_->set_sensitive(on);
  if (on) {
    spinner_.set_no_show_all(false);
    spinner_.show();
    spinner_.start();
    set_status("Working…  Esc cancels");
  } else {
    spinner_.stop();
    spinner_.hide();
  }
  lcd_.set_flags(active_memory_set(), busy_ || calc_pending_, settings_.show_tape);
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
      if (dst.input != src.input) {
        if (!(src.rpn || src.kind == LineKind::Rpn)) continue;
        dst.input = src.input;
      }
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
      dst.input_base = src.input_base;
      dst.programmer = src.programmer;
      dst.word_bits = src.word_bits;
      dst.word_signed = src.word_signed;
      dst.rpn = src.rpn;
    }
    tape().env = result.lines.empty() ? Environment{} : tape().environment_before(static_cast<int>(tape().lines.size()));
    if (result.have_preview && result.preview.value.ok()) preview_ = result.preview.value;
    else if (result.have_preview) preview_ = result.preview.value;
    applied = true;
    if (result.have_preview) {
      const bool incomplete = result.preview.incomplete || trim_copy(entry_.get_text()).empty();
      std::string err;
      if (!incomplete && !result.preview.value.ok()) err = result.preview.value.error();
      push_lcd(err.empty() && result.preview.value.ok() ? lcd_format(result.preview.value) : err, !err.empty(),
               !incomplete && (result.preview.value.ok() || !err.empty()));
      sync_tools();
    }
  }
  calc_pending_ = false;
  if (applied) {
    show_busy(false);
    tape_view_.refresh();
    // A heavy entry such as 5! was painted from the worker preview above.
    // Clearing it here wiped that result before the next frame.
    if (trim_copy(entry_.get_text()).empty()) {
      push_lcd("", false, false);
      continue_ans_ = editing_ < 0 && !tape().lines.empty() && tape().lines.back().error.empty() &&
                      tape().lines.back().result.ok();
    }
    sync_tools();
    refresh_status();
    if (std::getenv("LUNDUKE_CALC_SHOW") && !tape().lines.empty()) {
      const TapeLine& line = tape().lines.back();
      std::cerr << "line=" << line.input << " result=" << (line.error.empty() ? line.result.format(false, 12) : line.error)
                << "\n";
    }
  }
}

Options MainWindow::preview_options() const {
  Options opt = current_options();
  if (editing_ < 0 || editing_ >= static_cast<int>(tape().lines.size())) return opt;
  const TapeLine& line = tape().lines[static_cast<std::size_t>(editing_)];
  if (!line.programmer) return opt;
  opt.programmer = true;
  int base = line.input_base;
  if (base != 2 && base != 8 && base != 10 && base != 16) base = 10;
  opt.input_base = base;
  opt.bare_hex = base == 16;
  if (line.word_bits == 8 || line.word_bits == 16 || line.word_bits == 32 || line.word_bits == 64) {
    opt.word_bits = line.word_bits;
  }
  opt.word_signed = line.word_signed;
  return opt;
}

void MainWindow::refresh_preview() {
  if (in_rpn()) {
    refresh_rpn();
    return;
  }
  if (in_prog_rpn()) {
    refresh_prpn();
    return;
  }
  const Options opt = preview_options();
  const std::string text = entry_.get_text();
  const bool heavy = text.find('!') != std::string::npos || text.size() > 300;
  if (heavy) {
    if (editing_ < 0) submit_calc(-2);
    push_lcd("", false, false);
    set_status("Working…  Esc cancels");
    return;
  }
  Environment env = editing_ >= 0 ? tape().environment_before(editing_) : tape().env;
  ParseOutput parsed = engine_.parse(text, opt);
  EvalOutput ev = engine_.preview(text, env, opt);
  preview_ = ev.value;
  entry_truncated_ = ev.truncated;
  const bool incomplete = parsed.incomplete || ev.incomplete || trim_copy(text).empty();
  std::string err;
  if (!incomplete && !ev.value.ok()) err = ev.value.error();
  const bool show_result = !incomplete && (ev.value.ok() || !err.empty());
  push_lcd(err.empty() && ev.value.ok() ? lcd_format(ev.value) : err, !err.empty(), show_result);
  sync_tools();
  refresh_status();
}

Value MainWindow::active_result() const {
  if (in_prog_rpn()) return prpn_.x();
  if (in_rpn()) return rpn_.x();
  if (!trim_copy(entry_.get_text()).empty()) {
    return preview_.ok() ? preview_ : Value::rational(0);
  }
  if (editing_ < 0 && !tape().lines.empty()) {
    const TapeLine& line = tape().lines.back();
    if (line.error.empty() && line.result.ok()) return line.result;
  }
  return preview_.ok() ? preview_ : Value::rational(0);
}

void MainWindow::stamp_line_mode(TapeLine& line) {
  if (settings_.faceplate == 2) {
    line.programmer = true;
    line.input_base = settings_.prog_base;
    line.word_bits = settings_.word_bits;
    line.word_signed = settings_.word_signed;
  } else if (line.programmer) {
    // Keep a Programmer line's base and word size when it is edited from
    // Basic or Scientific. Overwriting those fields drops wrapping and NOT.
  } else {
    line.programmer = false;
    line.input_base = 10;
  }
}

std::string MainWindow::lcd_format(const Value& value) const {
  if (!value.ok()) return value.error();
  if (settings_.faceplate == 2) {
    return format_programmer(value, settings_.prog_base, settings_.word_bits, settings_.word_signed,
                             settings_.group_digits);
  }
  std::string shown = value.format(settings_.fraction, settings_.digits);
  if (settings_.group_digits) shown = group_digits(shown);
  return shown;
}

void MainWindow::push_lcd(const std::string& result, bool error, bool show_result) {
  lcd_.set_digits(settings_.digits);
  Glib::ustring base;
  Glib::ustring width;
  if (settings_.faceplate == 2) {
    if (settings_.prog_base == 16) base = "HEX";
    else if (settings_.prog_base == 8) base = "OCT";
    else if (settings_.prog_base == 2) base = "BIN";
    else base = "DEC";
    width = std::to_string(settings_.word_bits);
  }
  const Glib::ustring angle = settings_.faceplate == 2 ? Glib::ustring()
                                                       : (settings_.degrees ? "DEG" : "RAD");
  const std::string typed = sanitize_utf8(entry_.get_text().raw());
  int sel_lo = 0;
  int sel_hi = 0;
  if (!entry_.get_selection_bounds(sel_lo, sel_hi)) {
    sel_lo = 0;
    sel_hi = 0;
  }
  if (sel_lo > sel_hi) std::swap(sel_lo, sel_hi);
  if (!trim_copy(typed).empty()) {
    // The entry stays the large line. The live result, or an error, is the
    // smaller line above it.
    const bool show = show_result && !result.empty();
    lcd_.show_state(typed, entry_.get_position(), show ? sanitize_utf8(result) : std::string(), show && error, angle, base,
                    width, entry_.has_focus(), false, sel_lo, sel_hi);
    lcd_.set_flags(active_memory_set(), busy_ || calc_pending_, settings_.show_tape);
    return;
  }
  if (editing_ < 0 && !tape().lines.empty()) {
    const TapeLine& line = tape().lines.back();
    const bool bad = !line.error.empty();
    std::string shown;
    if (bad) shown = line.error;
    else if (line.result.ok() && settings_.faceplate == 2) {
      shown = format_programmer(line.result, settings_.prog_base, settings_.word_bits, settings_.word_signed,
                                settings_.group_digits);
    } else if (line.result.ok()) {
      shown = lcd_format(line.result);
    }
    if (bad || !shown.empty()) {
      lcd_.show_state(sanitize_utf8(line.input), 0, sanitize_utf8(shown), bad, angle, base, width, false, true);
      lcd_.set_flags(active_memory_set(), busy_ || calc_pending_, settings_.show_tape);
      return;
    }
  }
  (void)result;
  (void)error;
  (void)show_result;
  lcd_.show_state("", 0, "", false, angle, base, width, entry_.has_focus(), false);
  lcd_.set_flags(active_memory_set(), busy_ || calc_pending_, settings_.show_tape);
}

void MainWindow::refresh_status() {
  const char* face = settings_.faceplate == 0 ? "Basic"
                     : settings_.faceplate == 1 ? "Scientific"
                     : settings_.faceplate == 2 ? "Programmer"
                     : settings_.faceplate == 3 ? "RPN"
                                                : "Programmer RPN";
  std::string text = std::string(face) + "    ";
  if (in_prog_face()) {
    if (settings_.prog_base == 16) text += "Hex";
    else if (settings_.prog_base == 8) text += "Oct";
    else if (settings_.prog_base == 2) text += "Bin";
    else text += "Dec";
    if (in_prog_rpn()) text += settings_.rpn_unlimited ? "    Unlimited" : "    4-level";
  } else if (in_rpn()) {
    if (settings_.rpn_format == 1) text += "FIX " + std::to_string(settings_.rpn_places);
    else if (settings_.rpn_format == 2) text += "SCI " + std::to_string(settings_.rpn_places);
    else if (settings_.rpn_format == 3) text += "ENG " + std::to_string(settings_.rpn_places);
    else text += "Normal";
    text += settings_.rpn_unlimited ? "    Unlimited" : "    4-level";
  } else {
    text += settings_.degrees ? "Degrees" : "Radians";
  }
  text += settings_.fraction ? "    Fractions" : "    Decimals";
  text += "    " + std::to_string(settings_.digits) + " digits";
  if (in_rpn()) {
    if (rpn_.memory_set()) text += "    M";
  } else if (in_prog_rpn()) {
    if (prpn_.memory_set()) text += "    M";
  } else if (doc().memory_set && !(doc().memory.is_rational() && doc().memory.q() == 0)) {
    text += "    M";
  }
  if (entry_truncated_) text += "    Truncated toward zero";
  if (editing_ >= 0) {
    text += "    Editing line " + std::to_string(editing_ + 1);
  } else if (preview_.ok() && !trim_copy(entry_.get_text()).empty()) {
    text += preview_.is_rational() ? "    Exact" : "    Approximate";
  }
  if (in_prog_face()) {
    text += settings_.word_signed ? "    Signed " : "    Unsigned ";
    text += std::to_string(settings_.word_bits) + "-bit";
  }
  if (docs_.size() > 1 && active_doc_ >= 0 && active_doc_ < static_cast<int>(docs_.size())) {
    text += "    " + docs_[static_cast<std::size_t>(active_doc_)].title;
  }
  status_.set_text(text);
  status_.set_tooltip_text(text);
  lcd_.set_flags(active_memory_set(), busy_ || calc_pending_, settings_.show_tape);
}

void MainWindow::set_status(const Glib::ustring& text) {
  status_.set_text(text);
  status_.set_tooltip_text(text);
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
  } else if (face == 3 && !rpn_pad_) {
    rpn_pad_ = std::make_unique<Keypad>(Keypad::Face::Rpn);
    stack_.add(*rpn_pad_, "rpn");
    connect(*rpn_pad_);
    rpn_pad_->show_all();
  } else if (face == 4 && !prpn_pad_) {
    prpn_pad_ = std::make_unique<Keypad>(Keypad::Face::ProgrammerRpn);
    stack_.add(*prpn_pad_, "prpn");
    connect(*prpn_pad_);
    prpn_pad_->set_input_base(settings_.prog_base);
    prpn_pad_->show_all();
  }
}

void MainWindow::apply_rpn_settings() {
  rpn_.set_options(current_options());
  rpn_.set_stack_mode(settings_.rpn_unlimited ? StackMode::Unlimited : StackMode::Classic4);
  DisplayFormat fmt = DisplayFormat::Normal;
  if (settings_.rpn_format == 1) fmt = DisplayFormat::Fix;
  else if (settings_.rpn_format == 2) fmt = DisplayFormat::Sci;
  else if (settings_.rpn_format == 3) fmt = DisplayFormat::Eng;
  rpn_.set_format(fmt, settings_.rpn_places);
}

void MainWindow::refresh_rpn() {
  apply_rpn_settings();
  const auto rows = rpn_.display_rows();
  const bool classic = !settings_.rpn_unlimited;
  lcd_.set_rpn(true);
  lcd_.show_rpn(rows[0], rows[1], rows[2], rows[3], classic, rpn_.has_error(),
                settings_.degrees ? "DEG" : "RAD", true);
  Glib::ustring fmt;
  if (settings_.rpn_format == 1) fmt = "FIX";
  else if (settings_.rpn_format == 2) fmt = "SCI";
  else if (settings_.rpn_format == 3) fmt = "ENG";
  lcd_.set_rpn_flags(rpn_.has_lastx(), fmt, rpn_.depth());
  lcd_.set_flags(active_memory_set(), busy_ || calc_pending_, settings_.show_tape);
  refresh_status();
  update_history_menu();
}

void MainWindow::log_rpn(const std::string& text) {
  push_undo();
  if (rpn_.has_error()) tape().add_rpn_line(text, rpn_.x(), rpn_.error_text());
  else tape().add_rpn_line(text, rpn_.x());
  tape_view_.refresh();
  save_tape();
  tape_view_.scroll_to_bottom();
}

void MainWindow::note_rpn_history() {
  if (history_lock_) return;
  TapeDoc& current = doc();
  current.rpn_undo.push_back(rpn_.snapshot());
  current.rpn_tape_undo.push_back(capture_tape());
  if (current.rpn_undo.size() > 200) {
    current.rpn_undo.erase(current.rpn_undo.begin());
    current.rpn_tape_undo.erase(current.rpn_tape_undo.begin());
  }
  current.rpn_redo.clear();
  current.rpn_tape_redo.clear();
}

void MainWindow::undo_rpn() {
  TapeDoc& current = doc();
  if (current.rpn_undo.empty()) {
    update_history_menu();
    return;
  }
  history_lock_ = true;
  current.rpn_redo.push_back(rpn_.snapshot());
  current.rpn_tape_redo.push_back(capture_tape());
  rpn_.restore(current.rpn_undo.back());
  current.rpn_undo.pop_back();
  TapeMemento tape_before = current.rpn_tape_undo.back();
  current.rpn_tape_undo.pop_back();
  const bool tape_changed = !same_tape_memento(tape_before, capture_tape());
  if (tape_changed) {
    if (!current.undo.empty()) current.undo.pop_back();
    current.redo.push_back(capture_tape());
    tape().restore_memento(tape_before);
    recalc();
    save_tape();
  }
  history_lock_ = false;
  refresh_rpn();
  tape_view_.refresh();
  update_history_menu();
  set_status("Undone");
}

void MainWindow::redo_rpn() {
  TapeDoc& current = doc();
  if (current.rpn_redo.empty()) {
    update_history_menu();
    return;
  }
  history_lock_ = true;
  current.rpn_undo.push_back(rpn_.snapshot());
  current.rpn_tape_undo.push_back(capture_tape());
  rpn_.restore(current.rpn_redo.back());
  current.rpn_redo.pop_back();
  TapeMemento tape_after = current.rpn_tape_redo.back();
  current.rpn_tape_redo.pop_back();
  const bool tape_changed = !same_tape_memento(tape_after, capture_tape());
  if (tape_changed) {
    current.undo.push_back(capture_tape());
    if (!current.redo.empty()) current.redo.pop_back();
    tape().restore_memento(tape_after);
    recalc();
    save_tape();
  }
  history_lock_ = false;
  refresh_rpn();
  tape_view_.refresh();
  update_history_menu();
  set_status("Redone");
}

void MainWindow::rpn_command(const std::string& action) {
  apply_rpn_settings();
  note_rpn_history();
  std::string logged;
  if (action.size() == 5 && action.compare(0, 4, "rpn-") == 0 && action[4] >= '0' && action[4] <= '9') {
    rpn_.digit(action[4]);
    refresh_rpn();
    keep_entry_caret();
    return;
  }
  if (action == "rpn-dot") rpn_.decimal();
  else if (action == "rpn-eex") rpn_.eex();
  else if (action == "rpn-chs") rpn_.chs();
  else if (action == "rpn-enter") {
    const std::string shown = rpn_.entering() && !rpn_.entry().empty() ? rpn_.entry() : rpn_.tape_x();
    rpn_.enter();
    logged = shown + " ENTER";
  } else if (action == "rpn-bs") rpn_.backspace();
  else if (action == "rpn-clx" || action == "clear") {
    rpn_.clx();
    logged = "CLx";
  } else if (action == "rpn-drop") {
    rpn_.drop();
    logged = "DROP";
  } else if (action == "rpn-clst") {
    rpn_.clst();
    logged = "CLST";
  } else if (action == "rpn-swap") {
    rpn_.swap_xy();
    logged = "x<>y";
  } else if (action == "rpn-rdn") {
    rpn_.roll_down();
    logged = "Rdn";
  } else if (action == "rpn-rup") {
    rpn_.roll_up();
    logged = "Rup";
  } else if (action == "rpn-lastx") {
    rpn_.recall_lastx();
    logged = "LASTx";
  } else if (action == "rpn-sto") {
    rpn_.store();
    logged = "STO";
  } else if (action == "rpn-rcl") {
    rpn_.recall();
    logged = "RCL";
  } else if (action == "rpn-add" || action == "rpn-sub" || action == "rpn-mul" || action == "rpn-div" ||
             action == "rpn-pow" || action == "rpn-sin" || action == "rpn-cos" || action == "rpn-tan" ||
             action == "rpn-asin" || action == "rpn-acos" || action == "rpn-atan" || action == "rpn-ln" ||
             action == "rpn-log" || action == "rpn-exp" || action == "rpn-pow10" || action == "rpn-sqrt" ||
             action == "rpn-sq" || action == "rpn-inv" || action == "rpn-fact" || action == "rpn-pct") {
    const std::string operand = rpn_.entering() && !rpn_.entry().empty() ? rpn_.entry() : std::string();
    const char* op = "+";
    if (action == "rpn-add") {
      rpn_.binary('+');
      op = "+";
    } else if (action == "rpn-sub") {
      rpn_.binary('-');
      op = "-";
    } else if (action == "rpn-mul") {
      rpn_.binary('*');
      op = "*";
    } else if (action == "rpn-div") {
      rpn_.binary('/');
      op = "/";
    } else if (action == "rpn-pow") {
      rpn_.binary('^');
      op = "y^x";
    } else if (action == "rpn-sin") {
      rpn_.unary("sin");
      op = "sin";
    } else if (action == "rpn-cos") {
      rpn_.unary("cos");
      op = "cos";
    } else if (action == "rpn-tan") {
      rpn_.unary("tan");
      op = "tan";
    } else if (action == "rpn-asin") {
      rpn_.unary("asin");
      op = "asin";
    } else if (action == "rpn-acos") {
      rpn_.unary("acos");
      op = "acos";
    } else if (action == "rpn-atan") {
      rpn_.unary("atan");
      op = "atan";
    } else if (action == "rpn-ln") {
      rpn_.unary("ln");
      op = "ln";
    } else if (action == "rpn-log") {
      rpn_.unary("log");
      op = "log";
    } else if (action == "rpn-exp") {
      rpn_.unary("exp");
      op = "e^x";
    } else if (action == "rpn-pow10") {
      rpn_.unary("pow10");
      op = "10^x";
    } else if (action == "rpn-sqrt") {
      rpn_.unary("sqrt");
      op = "sqrt";
    } else if (action == "rpn-sq") {
      rpn_.unary("sq");
      op = "x^2";
    } else if (action == "rpn-inv") {
      rpn_.unary("inv");
      op = "1/x";
    } else if (action == "rpn-fact") {
      rpn_.unary("fact");
      op = "x!";
    } else {
      rpn_.percent();
      op = "%";
    }
    logged = operand.empty() ? std::string(op) : operand + " " + op;
  } else if (action == "rpn-pi") {
    rpn_.push_pi();
    logged = "pi";
  } else if (action == "rpn-e") {
    rpn_.push_e();
    logged = "e";
  } else if (action == "backspace") {
    rpn_.backspace();
  }
  if (!logged.empty()) log_rpn(logged);
  refresh_rpn();
  keep_entry_caret();
}

void MainWindow::set_rpn_unlimited(bool on) {
  if (!in_stack() && settings_.rpn_unlimited == on) {
    settings_.rpn_unlimited = on;
    settings_.save();
    return;
  }
  settings_.rpn_unlimited = on;
  apply_rpn_settings();
  apply_prpn_settings();
  settings_.save();
  sync_mode_menu();
  if (in_rpn()) refresh_rpn();
  if (in_prog_rpn()) refresh_prpn();
}

void MainWindow::set_rpn_format(int format) {
  if (format < 0 || format > 3) format = 0;
  settings_.rpn_format = format;
  apply_rpn_settings();
  settings_.save();
  sync_mode_menu();
  if (in_rpn()) refresh_rpn();
  if (in_prog_rpn()) refresh_prpn();
}

bool MainWindow::handle_rpn_key(GdkEventKey* event) {
  if (!event || !in_rpn()) return false;
  const guint k = event->keyval;
  if (event->state & GDK_CONTROL_MASK) return false;
  if (k >= GDK_KEY_0 && k <= GDK_KEY_9) {
    rpn_command(std::string("rpn-") + static_cast<char>('0' + (k - GDK_KEY_0)));
    if (rpn_pad_) rpn_pad_->flash_key(k);
    return true;
  }
  if (k >= GDK_KEY_KP_0 && k <= GDK_KEY_KP_9) {
    rpn_command(std::string("rpn-") + static_cast<char>('0' + (k - GDK_KEY_KP_0)));
    if (rpn_pad_) rpn_pad_->flash_key(k);
    return true;
  }
  const char* action = nullptr;
  if (k == GDK_KEY_period || k == GDK_KEY_KP_Decimal) action = "rpn-dot";
  else if (k == GDK_KEY_e || k == GDK_KEY_E) action = "rpn-eex";
  else if (k == GDK_KEY_Return || k == GDK_KEY_KP_Enter) action = "rpn-enter";
  else if (k == GDK_KEY_plus || k == GDK_KEY_KP_Add) action = "rpn-add";
  else if (k == GDK_KEY_minus || k == GDK_KEY_KP_Subtract) action = "rpn-sub";
  else if (k == GDK_KEY_asterisk || k == GDK_KEY_KP_Multiply) action = "rpn-mul";
  else if (k == GDK_KEY_slash || k == GDK_KEY_KP_Divide) action = "rpn-div";
  else if (k == GDK_KEY_asciicircum) action = "rpn-pow";
  else if (k == GDK_KEY_BackSpace) action = "rpn-bs";
  else if (k == GDK_KEY_Escape) action = "rpn-clx";
  else if (k == GDK_KEY_percent) action = "rpn-pct";
  else if (k == GDK_KEY_n || k == GDK_KEY_N || k == GDK_KEY_underscore) action = "rpn-chs";
  else if (k == GDK_KEY_s || k == GDK_KEY_S) action = "rpn-swap";
  if (action) {
    rpn_command(action);
    if (rpn_pad_) rpn_pad_->flash_key(k);
    return true;
  }
  // Swallow leftover typing so it cannot land in the hidden algebraic entry.
  if (k == GDK_KEY_Shift_L || k == GDK_KEY_Shift_R || k == GDK_KEY_Control_L || k == GDK_KEY_Control_R ||
      k == GDK_KEY_Alt_L || k == GDK_KEY_Alt_R || k == GDK_KEY_Meta_L || k == GDK_KEY_Meta_R ||
      k == GDK_KEY_Super_L || k == GDK_KEY_Super_R || k == GDK_KEY_Caps_Lock || k == GDK_KEY_Tab ||
      k == GDK_KEY_ISO_Left_Tab) {
    return false;
  }
  if (k >= GDK_KEY_F1 && k <= GDK_KEY_F12) return false;
  const guint32 uni = gdk_keyval_to_unicode(k);
  if (uni != 0) return true;
  return false;
}

void MainWindow::apply_prpn_settings() {
  prpn_.set_stack_mode(settings_.rpn_unlimited ? StackMode::Unlimited : StackMode::Classic4);
  prpn_.set_width(settings_.word_bits);
  prpn_.set_signed(settings_.word_signed);
  prpn_.set_base(settings_.prog_base);
}

void MainWindow::refresh_prpn() {
  apply_prpn_settings();
  const auto rows = prpn_.display_rows();
  const bool classic = !settings_.rpn_unlimited;
  lcd_.set_rpn(true);
  lcd_.show_rpn(rows[0], rows[1], rows[2], rows[3], classic, prpn_.has_error(), Glib::ustring(), true);
  lcd_.set_rpn_prog(prpn_.base_label(), prpn_.width_label());
  lcd_.set_rpn_flags(prpn_.has_lastx(), Glib::ustring(), prpn_.depth());
  lcd_.set_flags(active_memory_set(), busy_ || calc_pending_, settings_.show_tape);
  if (prog_) prog_->show_word(word_view(prpn_.x(), settings_.word_bits, settings_.word_signed));
  if (prpn_pad_) prpn_pad_->set_input_base(settings_.prog_base);
  refresh_status();
  update_history_menu();
  sync_tools();
}

void MainWindow::log_prpn(const std::string& text) {
  push_undo();
  if (prpn_.has_error()) tape().add_rpn_line(text, prpn_.x(), prpn_.error_text());
  else tape().add_rpn_line(text, prpn_.x());
  tape_view_.refresh();
  save_tape();
  tape_view_.scroll_to_bottom();
}

void MainWindow::note_prpn_history() {
  if (history_lock_) return;
  TapeDoc& current = doc();
  current.prpn_undo.push_back(prpn_.snapshot());
  current.prpn_tape_undo.push_back(capture_tape());
  if (current.prpn_undo.size() > 200) {
    current.prpn_undo.erase(current.prpn_undo.begin());
    current.prpn_tape_undo.erase(current.prpn_tape_undo.begin());
  }
  current.prpn_redo.clear();
  current.prpn_tape_redo.clear();
}

void MainWindow::undo_prpn() {
  TapeDoc& current = doc();
  if (current.prpn_undo.empty()) {
    update_history_menu();
    return;
  }
  history_lock_ = true;
  current.prpn_redo.push_back(prpn_.snapshot());
  current.prpn_tape_redo.push_back(capture_tape());
  prpn_.restore(current.prpn_undo.back());
  current.prpn_undo.pop_back();
  TapeMemento tape_before = current.prpn_tape_undo.back();
  current.prpn_tape_undo.pop_back();
  const bool tape_changed = !same_tape_memento(tape_before, capture_tape());
  if (tape_changed) {
    if (!current.undo.empty()) current.undo.pop_back();
    current.redo.push_back(capture_tape());
    tape().restore_memento(tape_before);
    recalc();
    save_tape();
  }
  history_lock_ = false;
  refresh_prpn();
  tape_view_.refresh();
  update_history_menu();
  set_status("Undone");
}

void MainWindow::redo_prpn() {
  TapeDoc& current = doc();
  if (current.prpn_redo.empty()) {
    update_history_menu();
    return;
  }
  history_lock_ = true;
  current.prpn_undo.push_back(prpn_.snapshot());
  current.prpn_tape_undo.push_back(capture_tape());
  prpn_.restore(current.prpn_redo.back());
  current.prpn_redo.pop_back();
  TapeMemento tape_after = current.prpn_tape_redo.back();
  current.prpn_tape_redo.pop_back();
  const bool tape_changed = !same_tape_memento(tape_after, capture_tape());
  if (tape_changed) {
    current.undo.push_back(capture_tape());
    if (!current.redo.empty()) current.redo.pop_back();
    tape().restore_memento(tape_after);
    recalc();
    save_tape();
  }
  history_lock_ = false;
  refresh_prpn();
  tape_view_.refresh();
  update_history_menu();
  set_status("Redone");
}

void MainWindow::prpn_command(const std::string& action) {
  apply_prpn_settings();
  note_prpn_history();
  std::string logged;
  if (action.size() == 6 && action.compare(0, 5, "prpn-") == 0 && action[5] >= '0' && action[5] <= '9') {
    prpn_.digit(action[5]);
    refresh_prpn();
    keep_entry_caret();
    return;
  }
  if (action.size() == 6 && action.compare(0, 5, "prpn-") == 0 && action[5] >= 'A' && action[5] <= 'F') {
    prpn_.digit(action[5]);
    refresh_prpn();
    keep_entry_caret();
    return;
  }
  if (action == "prpn-chs") prpn_.chs();
  else if (action == "prpn-enter") {
    const std::string shown = prpn_.entering() && !prpn_.entry().empty() ? prpn_.entry() : prpn_.tape_x();
    prpn_.enter();
    logged = shown + " ENTER";
  } else if (action == "prpn-bs" || action == "backspace") prpn_.backspace();
  else if (action == "prpn-clx" || action == "clear") {
    prpn_.clx();
    logged = "CLx";
  } else if (action == "prpn-drop") {
    prpn_.drop();
    logged = "DROP";
  } else if (action == "prpn-clst") {
    prpn_.clst();
    logged = "CLST";
  } else if (action == "prpn-swap") {
    prpn_.swap_xy();
    logged = "x<>y";
  } else if (action == "prpn-rdn") {
    prpn_.roll_down();
    logged = "Rdn";
  } else if (action == "prpn-rup") {
    prpn_.roll_up();
    logged = "Rup";
  } else if (action == "prpn-lastx") {
    prpn_.recall_lastx();
    logged = "LASTx";
  } else if (action == "prpn-sto") {
    prpn_.store();
    logged = "STO";
  } else if (action == "prpn-rcl") {
    prpn_.recall();
    logged = "RCL";
  } else if (action == "prpn-flt") {
    open_tool("float");
  } else if (action == "prpn-add" || action == "prpn-sub" || action == "prpn-mul" || action == "prpn-div" ||
             action == "prpn-mod" || action == "prpn-and" || action == "prpn-or" || action == "prpn-xor" ||
             action == "prpn-shl" || action == "prpn-shr" || action == "prpn-asr" || action == "prpn-rol" ||
             action == "prpn-ror" || action == "prpn-not" || action == "prpn-clz" || action == "prpn-pop" ||
             action == "prpn-bswap") {
    const std::string operand = prpn_.entering() && !prpn_.entry().empty() ? prpn_.entry() : std::string();
    const char* op = "+";
    if (action == "prpn-add") {
      prpn_.binary("+");
      op = "+";
    } else if (action == "prpn-sub") {
      prpn_.binary("-");
      op = "-";
    } else if (action == "prpn-mul") {
      prpn_.binary("*");
      op = "*";
    } else if (action == "prpn-div") {
      prpn_.binary("/");
      op = "/";
    } else if (action == "prpn-mod") {
      prpn_.binary("mod");
      op = "MOD";
    } else if (action == "prpn-and") {
      prpn_.binary("and");
      op = "AND";
    } else if (action == "prpn-or") {
      prpn_.binary("or");
      op = "OR";
    } else if (action == "prpn-xor") {
      prpn_.binary("xor");
      op = "XOR";
    } else if (action == "prpn-shl") {
      prpn_.binary("shl");
      op = "SHL";
    } else if (action == "prpn-shr") {
      prpn_.binary("shr");
      op = "SHR";
    } else if (action == "prpn-asr") {
      prpn_.binary("asr");
      op = "ASR";
    } else if (action == "prpn-rol") {
      prpn_.binary("rol");
      op = "ROL";
    } else if (action == "prpn-ror") {
      prpn_.binary("ror");
      op = "ROR";
    } else if (action == "prpn-not") {
      prpn_.unary("not");
      op = "NOT";
    } else if (action == "prpn-clz") {
      prpn_.unary("clz");
      op = "CLZ";
    } else if (action == "prpn-pop") {
      prpn_.unary("pop");
      op = "POP";
    } else {
      prpn_.unary("bswap");
      op = "BSWAP";
    }
    logged = operand.empty() ? std::string(op) : operand + " " + op;
  }
  if (!logged.empty()) log_prpn(logged);
  refresh_prpn();
  keep_entry_caret();
}

bool MainWindow::handle_prpn_key(GdkEventKey* event) {
  if (!event || !in_prog_rpn()) return false;
  const guint k = event->keyval;
  if (event->state & GDK_CONTROL_MASK) return false;
  if (k >= GDK_KEY_0 && k <= GDK_KEY_9) {
    prpn_command(std::string("prpn-") + static_cast<char>('0' + (k - GDK_KEY_0)));
    if (prpn_pad_) prpn_pad_->flash_key(k);
    return true;
  }
  if (k >= GDK_KEY_KP_0 && k <= GDK_KEY_KP_9) {
    prpn_command(std::string("prpn-") + static_cast<char>('0' + (k - GDK_KEY_KP_0)));
    if (prpn_pad_) prpn_pad_->flash_key(k);
    return true;
  }
  if (settings_.prog_base == 16) {
    char hex = 0;
    if (k >= GDK_KEY_a && k <= GDK_KEY_f) hex = static_cast<char>('A' + (k - GDK_KEY_a));
    else if (k >= GDK_KEY_A && k <= GDK_KEY_F) hex = static_cast<char>('A' + (k - GDK_KEY_A));
    if (hex) {
      prpn_command(std::string("prpn-") + hex);
      if (prpn_pad_) prpn_pad_->flash_key(k);
      return true;
    }
  }
  const char* action = nullptr;
  if (k == GDK_KEY_Return || k == GDK_KEY_KP_Enter) action = "prpn-enter";
  else if (k == GDK_KEY_plus || k == GDK_KEY_KP_Add) action = "prpn-add";
  else if (k == GDK_KEY_minus || k == GDK_KEY_KP_Subtract) action = "prpn-sub";
  else if (k == GDK_KEY_asterisk || k == GDK_KEY_KP_Multiply) action = "prpn-mul";
  else if (k == GDK_KEY_slash || k == GDK_KEY_KP_Divide) action = "prpn-div";
  else if (k == GDK_KEY_ampersand) action = "prpn-and";
  else if (k == GDK_KEY_bar) action = "prpn-or";
  else if (k == GDK_KEY_asciicircum) action = "prpn-xor";
  else if (k == GDK_KEY_asciitilde) action = "prpn-not";
  else if (k == GDK_KEY_BackSpace) action = "prpn-bs";
  else if (k == GDK_KEY_Escape) action = "prpn-clx";
  else if (k == GDK_KEY_n || k == GDK_KEY_N || k == GDK_KEY_underscore) action = "prpn-chs";
  else if (k == GDK_KEY_s || k == GDK_KEY_S) action = "prpn-swap";
  if (action) {
    prpn_command(action);
    if (prpn_pad_) prpn_pad_->flash_key(k);
    return true;
  }
  if (k == GDK_KEY_Shift_L || k == GDK_KEY_Shift_R || k == GDK_KEY_Control_L || k == GDK_KEY_Control_R ||
      k == GDK_KEY_Alt_L || k == GDK_KEY_Alt_R || k == GDK_KEY_Meta_L || k == GDK_KEY_Meta_R ||
      k == GDK_KEY_Super_L || k == GDK_KEY_Super_R || k == GDK_KEY_Caps_Lock || k == GDK_KEY_Tab ||
      k == GDK_KEY_ISO_Left_Tab) {
    return false;
  }
  if (k >= GDK_KEY_F1 && k <= GDK_KEY_F12) return false;
  const guint32 uni = gdk_keyval_to_unicode(k);
  if (uni != 0) return true;
  return false;
}

void MainWindow::ensure_programmer() {
  if (prog_) return;
  prog_ = std::make_unique<ProgFace>();
  prog_->set_base(settings_.prog_base);
  prog_->set_width(settings_.word_bits);
  prog_->set_signed(settings_.word_signed);
  prog_->set_show_bits(settings_.show_bits);
  prog_->signal_base.connect([this](int base) { set_prog_base(base); });
  prog_->signal_width.connect([this](int bits) { set_prog_width(bits); });
  prog_->signal_signed.connect([this](bool on) {
    if (updating_) return;
    set_prog_signed(on);
  });
  prog_->signal_show_bits.connect([this](bool on) {
    settings_.show_bits = on;
    sync_min_size();
  });
  prog_->signal_toggle_bit.connect([this](int bit) { toggle_bit(bit); });
  right_.pack_start(*prog_, Gtk::PACK_SHRINK);
  right_.reorder_child(*prog_, 1);
  prog_->show_all();
  prog_->set_show_bits(settings_.show_bits);
  if (prog_pad_) prog_pad_->set_input_base(settings_.prog_base);
  if (prpn_pad_) prpn_pad_->set_input_base(settings_.prog_base);
}

void MainWindow::set_prog_base(int base) {
  if (!in_prog_face()) return;
  if (base != 2 && base != 8 && base != 10 && base != 16) base = 10;
  const int old_base = settings_.prog_base;
  settings_.prog_base = base;
  if (prog_) prog_->set_base(base);
  if (prog_pad_) prog_pad_->set_input_base(base);
  if (prpn_pad_) prpn_pad_->set_input_base(base);
  sync_mode_menu();
  tape_view_.refresh();
  refresh_status();
  if (in_prog_rpn()) {
    apply_prpn_settings();
    refresh_prpn();
    return;
  }
  if (old_base != base) rewrite_entry_base(old_base, base);
  refresh_preview();
}

void MainWindow::rewrite_entry_base(int old_base, int new_base) {
  std::string text = trim_copy(entry_.get_text());
  if (text.empty()) return;
  // Only a bare integer is rewritten. An expression keeps its spelling.
  std::size_t i = 0;
  if (text[0] == '-' || text[0] == '+') i = 1;
  if (i >= text.size()) return;
  auto digit_ok = [old_base](char c) {
    int v = -1;
    if (c >= '0' && c <= '9') v = c - '0';
    else if (c >= 'a' && c <= 'f') v = 10 + c - 'a';
    else if (c >= 'A' && c <= 'F') v = 10 + c - 'A';
    return v >= 0 && v < old_base;
  };
  for (; i < text.size(); ++i) {
    if (!digit_ok(text[i])) return;
  }
  Options opt = current_options();
  opt.programmer = true;
  opt.input_base = old_base;
  opt.bare_hex = old_base == 16;
  Environment env;
  EvalOutput ev = engine_.preview(text, env, opt);
  if (!ev.value.ok() || !ev.value.is_rational()) return;
  mpq_class q = ev.value.q();
  if (q.get_den() != 1) return;
  // Keep the exact integer. The word size only changes the programmer view,
  // so BYTE 300 becomes 12C in hex, not the masked 2C.
  mpz_class n;
  mpz_set(n.get_mpz_t(), q.get_num_mpz_t());
  const bool neg = n < 0;
  if (neg) n = -n;
  std::string entry = n.get_str(new_base);
  if (new_base == 16) {
    for (char& c : entry) {
      if (c >= 'a' && c <= 'f') c = static_cast<char>(c - 'a' + 'A');
    }
  }
  if (neg) entry.insert(entry.begin(), '-');
  if (entry.empty() || entry.find_first_not_of("0123456789ABCDEFabcdef-") != std::string::npos) return;
  updating_ = true;
  entry_.set_text(entry);
  entry_.set_position(static_cast<int>(entry_.get_text().size()));
  updating_ = false;
}

void MainWindow::set_prog_width(int bits) {
  if (!in_prog_face()) return;
  if (bits != 8 && bits != 16 && bits != 32 && bits != 64) bits = 64;
  settings_.word_bits = bits;
  if (prog_) prog_->set_width(bits);
  // Stored results stay exact. The LCD, base rows, bit grid, and tools
  // show that value masked to this word.
  sync_mode_menu();
  tape_view_.refresh();
  sync_tools();
  if (in_prog_rpn()) {
    apply_prpn_settings();
    refresh_prpn();
    return;
  }
  refresh_preview();
}

void MainWindow::set_prog_signed(bool on) {
  if (!in_prog_face()) return;
  settings_.word_signed = on;
  if (prog_) prog_->set_signed(on);
  sync_mode_menu();
  tape_view_.refresh();
  sync_tools();
  if (in_prog_rpn()) {
    apply_prpn_settings();
    refresh_prpn();
    return;
  }
  refresh_preview();
}

void MainWindow::sync_tools() {
  const Value shown = active_result();
  const Value tool = shown.ok() ? shown : Value::rational(0);
  if (in_prog_face() && prog_) {
    prog_->show_word(word_view(tool, settings_.word_bits, settings_.word_signed));
  }
  if (float_win_ && float_win_->get_visible()) float_win_->show_value(tool, settings_.word_bits, settings_.word_signed);
  if (ascii_win_ && ascii_win_->get_visible()) ascii_win_->show_value(tool, settings_.word_bits, settings_.word_signed);
  if (field_win_ && field_win_->get_visible()) field_win_->show_value(tool, settings_.word_bits, settings_.word_signed);
}

void MainWindow::open_tool(const std::string& name) {
  if (!in_prog_face()) return;
  if (in_prog_rpn() && name != "float") return;
  auto take_literal = [this](const std::string& literal) {
    std::uint64_t pattern = 0;
    int hold_bits = 0;
    const bool parsed = parse_bits_literal(literal, pattern, hold_bits);
    std::string width_note;
    if (parsed && hold_bits > settings_.word_bits) {
      set_prog_width(hold_bits);
      width_note = "Word size is now " + std::to_string(hold_bits) + "-bit";
    }
    if (in_prog_rpn()) {
      note_prpn_history();
      if (parsed) prpn_.set_x_bits(pattern);
      else prpn_.paste_text(literal);
      log_prpn("bits");
      refresh_prpn();
      if (!width_note.empty()) set_status(width_note);
      return;
    }
    updating_ = true;
    entry_.set_text(literal);
    entry_.set_position(static_cast<int>(literal.size()));
    updating_ = false;
    if (editing_ >= 0) {
      tape().set_line(editing_, literal);
      recalc_from(editing_);
    }
    refresh_preview();
    if (!width_note.empty()) set_status(width_note);
  };
  if (name == "float") {
    if (!float_win_) {
      float_win_ = std::make_unique<FloatWindow>(*this);
      float_win_->signal_literal.connect(take_literal);
    }
    if (settings_.word_bits <= 32) float_win_->set_float64(false);
    else float_win_->set_float64(true);
    float_win_->present();
  } else if (name == "ascii") {
    if (!ascii_win_) {
      ascii_win_ = std::make_unique<AsciiWindow>(*this);
      ascii_win_->signal_insert.connect([this](const Glib::ustring& text) { insert_text(text); });
    }
    ascii_win_->present();
  } else if (name == "fields" || name == "field") {
    if (!field_win_) {
      field_win_ = std::make_unique<FieldWindow>(*this);
      field_win_->signal_literal.connect(take_literal);
    }
    field_win_->present();
  } else {
    return;
  }
  sync_tools();
}

void MainWindow::sync_lcd_caret() {
  int sel_lo = 0;
  int sel_hi = 0;
  if (!entry_.get_selection_bounds(sel_lo, sel_hi)) {
    sel_lo = 0;
    sel_hi = 0;
  }
  lcd_.set_cursor(entry_.get_position());
  lcd_.set_selection(sel_lo, sel_hi);
}

int MainWindow::tape_span() const {
  int pos = settings_.paned_basic;
  if (settings_.faceplate == 1) pos = settings_.paned_sci;
  else if (settings_.faceplate == 2) pos = settings_.paned_prog;
  else if (settings_.faceplate == 3) pos = settings_.paned_rpn;
  else if (settings_.faceplate == 4) pos = settings_.paned_prog_rpn;
  if (settings_.show_tape && paned_.get_parent() == &root_) {
    int width = get_allocated_width();
    if (width < 400) width = settings_.width;
    const int live = width - paned_.get_position();
    // A squeezed pane is not the width to subtract when the tape closes.
    if (live >= pos) pos = live;
  }
  if (pos < 240) pos = 240;
  return pos;
}

bool MainWindow::monitor_workarea(int& x, int& y, int& w, int& h) {
  x = 0;
  y = 0;
  w = 0;
  h = 0;
  auto display = get_display();
  Glib::RefPtr<Gdk::Monitor> monitor;
  if (display) {
    if (get_window()) monitor = display->get_monitor_at_window(get_window());
    if (!monitor) monitor = display->get_primary_monitor();
    if (!monitor && display->get_n_monitors() > 0) monitor = display->get_monitor(0);
  }
  if (monitor) {
    Gdk::Rectangle work;
    monitor->get_workarea(work);
    x = work.get_x();
    y = work.get_y();
    w = work.get_width();
    h = work.get_height();
  } else if (get_screen()) {
    w = get_screen()->get_width();
    h = get_screen()->get_height();
  }
  return w > 0 && h > 0;
}

void MainWindow::frame_insets(int& left, int& right, int& top, int& bottom) const {
  left = 0;
  right = 0;
  top = 0;
  bottom = 0;
  auto win = get_window();
  if (!win) return;
  Gdk::Rectangle frame;
  win->get_frame_extents(frame);
  int ox = 0;
  int oy = 0;
  win->get_origin(ox, oy);
  const int cw = win->get_width();
  const int ch = win->get_height();
  left = ox - frame.get_x();
  top = oy - frame.get_y();
  right = frame.get_x() + frame.get_width() - (ox + cw);
  bottom = frame.get_y() + frame.get_height() - (oy + ch);
  if (left < 0) left = 0;
  if (right < 0) right = 0;
  if (top < 0) top = 0;
  if (bottom < 0) bottom = 0;
}

void MainWindow::clamp_to_workarea(int& w, int& h, bool reposition) {
  int wx = 0;
  int wy = 0;
  int ww = 0;
  int wh = 0;
  if (!monitor_workarea(wx, wy, ww, wh)) return;
  int left = 0;
  int right = 0;
  int top = 0;
  int bottom = 0;
  frame_insets(left, right, top, bottom);
  const int max_w = ww - left - right;
  const int max_h = wh - top - bottom;
  if (max_w > 0 && w > max_w) w = max_w;
  if (max_h > 0 && h > max_h) h = max_h;
  if (!reposition || !get_mapped() || !get_window()) return;
  // gtk_window_get_position() is the value gtk_window_move() wants, which on
  // xfwm4 is the frame origin. The client origin is what the insets apply to.
  int ox = 0;
  int oy = 0;
  get_window()->get_origin(ox, oy);
  int nx = ox;
  int ny = oy;
  if (nx - left < wx) nx = wx + left;
  if (ny - top < wy) ny = wy + top;
  if (nx + w + right > wx + ww) nx = wx + ww - w - right;
  if (ny + h + bottom > wy + wh) ny = wy + wh - h - bottom;
  if (nx != ox || ny != oy) {
    int px = 0;
    int py = 0;
    get_position(px, py);
    move(px + (nx - ox), py + (ny - oy));
  }
}

void MainWindow::fit_frame_to_workarea() {
  if (!get_mapped() || !get_window()) return;
  const auto state = get_window()->get_state();
  if (state & (Gdk::WINDOW_STATE_MAXIMIZED | Gdk::WINDOW_STATE_FULLSCREEN | Gdk::WINDOW_STATE_ICONIFIED)) {
    return;
  }
  int w = 0;
  int h = 0;
  get_size(w, h);
  if (w < 200 || h < 200) return;
  const int before_w = w;
  const int before_h = h;
  clamp_to_workarea(w, h, true);
  if (w != before_w || h != before_h) {
    settings_.width = w;
    settings_.height = h;
    tape_goal_w_ = w;
    resize(w, h);
    if (get_window()) get_window()->resize(w, h);
    fit_paned();
  }
}

void MainWindow::arm_frame_clamp() {
  // Launch and restore can land before xfwm4 publishes frame extents. Recheck
  // until those extents appear, then leave ordinary user moves and resizes alone.
  await_frame_clamp_ = true;
  frame_clamp_tries_ = 0;
  fit_frame_to_workarea();
  if (frame_clamp_conn_.connected()) frame_clamp_conn_.disconnect();
  frame_clamp_conn_ = Glib::signal_timeout().connect(
      [this] {
        if (destroying_ || !await_frame_clamp_) return false;
        int left = 0;
        int right = 0;
        int top = 0;
        int bottom = 0;
        frame_insets(left, right, top, bottom);
        fit_frame_to_workarea();
        ++frame_clamp_tries_;
        bool frame_fits = false;
        if (get_window()) {
          int wx = 0;
          int wy = 0;
          int ww = 0;
          int wh = 0;
          Gdk::Rectangle frame;
          get_window()->get_frame_extents(frame);
          if (monitor_workarea(wx, wy, ww, wh)) {
            frame_fits = frame.get_x() >= wx && frame.get_y() >= wy &&
                         frame.get_x() + frame.get_width() <= wx + ww &&
                         frame.get_y() + frame.get_height() <= wy + wh;
          }
        }
        if ((frame_fits && left > 0 && right > 0 && top > 0 && bottom > 0) || frame_clamp_tries_ >= 40) {
          await_frame_clamp_ = false;
          return false;
        }
        return true;
      },
      50);
}

bool MainWindow::on_configure_event(GdkEventConfigure* event) {
  const bool handled = Gtk::Window::on_configure_event(event);
  if (await_frame_clamp_) {
    int left = 0;
    int right = 0;
    int top = 0;
    int bottom = 0;
    frame_insets(left, right, top, bottom);
    fit_frame_to_workarea();
    if (left > 0 && right > 0 && top > 0 && bottom > 0 && get_window()) {
      int wx = 0;
      int wy = 0;
      int ww = 0;
      int wh = 0;
      Gdk::Rectangle frame;
      get_window()->get_frame_extents(frame);
      if (monitor_workarea(wx, wy, ww, wh) && frame.get_x() >= wx &&
          frame.get_x() + frame.get_width() <= wx + ww) {
        await_frame_clamp_ = false;
      }
    }
  }
  return handled;
}

void MainWindow::resize_for_tape(bool on) {
  int w = 0;
  int h = 0;
  get_size(w, h);
  if (w < 200) w = settings_.width;
  if (h < 200) h = settings_.height;
  // A toggle that lands mid-animation must use the width already requested,
  // not the in-between size the last frame happened to show.
  if (tape_animating_ && tape_goal_w_ > 200) w = tape_goal_w_;
  const int span = tape_span();
  if (on) {
    tape_closed_w_ = w;
    const int before = w;
    w += span;
    clamp_to_workarea(w, h, false);
    tape_open_span_ = w - before;
    if (tape_open_span_ < 0) tape_open_span_ = 0;
    tape_open_w_ = w;
  } else {
    if (tape_closed_w_ > 0) {
      // Restore the width from before the tape opened, plus any resize the
      // user made while the tape was showing.
      w = tape_closed_w_ + (w - tape_open_w_);
    } else if (tape_open_span_ >= 0) {
      w -= tape_open_span_;
    } else {
      w -= span;
    }
    tape_open_span_ = -1;
    tape_closed_w_ = 0;
    tape_open_w_ = 0;
  }
  const int min_w = window_min_width(settings_.faceplate, on);
  if (w < min_w) w = min_w;
  if (h < 480) h = settings_.height > 0 ? settings_.height : 600;
  clamp_to_workarea(w, h, true);
  settings_.width = w;
  settings_.height = h;
  layout_width_ = w;
  tape_goal_w_ = w;
  set_default_size(w, h);
  if (!get_mapped() || std::getenv("LUNDUKE_CALC_NOANIM")) {
    tape_animating_ = false;
    resize(w, h);
    if (get_window()) get_window()->resize(w, h);
    fit_paned();
    fit_frame_to_workarea();
    layout_width_ = 0;
    return;
  }
  int start_w = 0;
  int start_h = 0;
  get_size(start_w, start_h);
  if (start_w < 200) start_w = w;
  const int target = w;
  const int height = h;
  tape_animating_ = true;
  auto step = std::make_shared<int>(0);
  if (tape_resize_conn_.connected()) tape_resize_conn_.disconnect();
  if (tape_settle_conn_.connected()) tape_settle_conn_.disconnect();
  tape_resize_conn_ = Glib::signal_timeout().connect(
      [this, start_w, target, height, step] {
        if (destroying_) return false;
        ++*step;
        const double t = std::min(1.0, *step / 8.0);
        const int now = start_w + static_cast<int>((target - start_w) * t);
        layout_width_ = now;
        resize(now, height);
        if (get_window()) get_window()->resize(now, height);
        fit_paned();
        if (*step >= 8) {
          layout_width_ = target;
          resize(target, height);
          if (get_window()) get_window()->resize(target, height);
          fit_paned();
          // The last resize is not allocated yet. Keep the animation state
          // until the window actually reaches that width, then fit the tape.
          if (tape_settle_conn_.connected()) tape_settle_conn_.disconnect();
          tape_settle_conn_ = Glib::signal_timeout().connect(
              [this] {
                settle_tape_resize(true);
                return false;
              },
              80);
          return false;
        }
        return true;
      },
      16);
}

void MainWindow::settle_tape_resize(bool force) {
  if (!tape_animating_) return;
  const int allocated = get_allocated_width();
  // layout_width_ is the current animation step, not the final size. Settling
  // when a step lands would treat a mid-toggle width as finished.
  if (!force && tape_goal_w_ > 0 && std::abs(allocated - tape_goal_w_) > 2) {
    int wx = 0;
    int wy = 0;
    int ww = 0;
    int wh = 0;
    int left = 0;
    int right = 0;
    int top = 0;
    int bottom = 0;
    bool clamped = false;
    if (monitor_workarea(wx, wy, ww, wh)) {
      frame_insets(left, right, top, bottom);
      const int max_w = ww - left - right;
      if (max_w > 0 && allocated + 2 >= max_w && tape_goal_w_ >= max_w) clamped = true;
    }
    if (!clamped) return;
  }
  tape_animating_ = false;
  layout_width_ = 0;
  if (allocated >= 400) tape_goal_w_ = allocated;
  if (settings_.show_tape) fit_paned();
  fit_frame_to_workarea();
}

void MainWindow::set_show_tape(bool on) {
  const bool changed = settings_.show_tape != on;
  if (changed && on && get_mapped()) resize_for_tape(true);
  settings_.show_tape = on;
  apply_tape_visibility();
  if (changed && !on && get_mapped()) resize_for_tape(false);
  sync_min_size();
  if (!get_mapped() || std::getenv("LUNDUKE_CALC_NOANIM")) layout_width_ = 0;
  if (mi_tape_ && mi_tape_->get_active() != on) {
    const bool was = updating_;
    updating_ = true;
    mi_tape_->set_active(on);
    updating_ = was;
  }
  settings_.save();
}

void MainWindow::apply_tape_visibility() {
  auto detach = [](Gtk::Widget& widget) {
    if (auto* parent = dynamic_cast<Gtk::Container*>(widget.get_parent())) parent->remove(widget);
  };
  if (settings_.show_tape) {
    if (right_.get_parent() != &paned_) {
      detach(right_);
      paned_.pack1(right_, true, true);
    }
    if (notebook_.get_parent() != &paned_) {
      detach(notebook_);
      paned_.pack2(notebook_, true, true);
    }
    if (paned_.get_parent() != &root_) {
      detach(paned_);
      root_.pack_start(paned_, Gtk::PACK_EXPAND_WIDGET);
      root_.reorder_child(paned_, 1);
    }
    notebook_.set_no_show_all(false);
    notebook_.show_all();
    notebook_.set_show_tabs(false);
    notebook_.set_show_border(false);
    paned_.show();
    right_.show();
    fit_paned();
  } else if (right_.get_parent() != &root_ || paned_.get_parent() == &root_) {
    // Drop the pane entirely. A hidden child still leaves the splitter gutter.
    if (right_.get_parent() == &paned_) paned_.remove(right_);
    if (paned_.get_parent() == &root_) root_.remove(paned_);
    if (right_.get_parent() != &root_) {
      detach(right_);
      root_.pack_start(right_, Gtk::PACK_EXPAND_WIDGET);
      root_.reorder_child(right_, 1);
    }
    notebook_.set_no_show_all(true);
    notebook_.hide();
    right_.show();
  }
  lcd_.set_flags(active_memory_set(), busy_ || calc_pending_, settings_.show_tape);
  queue_resize();
}

void MainWindow::fit_paned() {
  if (!settings_.show_tape) return;
  const int allocated = get_allocated_width();
  int width = allocated;
  if (!get_mapped() || allocated < 400) {
    // A resize requested in the same turn has not landed in the allocation yet.
    if (layout_width_ > width) width = layout_width_;
    if (settings_.width > width) width = settings_.width;
    if (width < 400) width = settings_.width > 0 ? settings_.width : 800;
  } else if (tape_animating_ && layout_width_ > allocated + 2) {
    // Follow the grow animation only while the window can still take that size.
    // A work-area-clamped window keeps the live allocation so the tape stays visible.
    int wx = 0;
    int wy = 0;
    int ww = 0;
    int wh = 0;
    int left = 0;
    int right = 0;
    int top = 0;
    int bottom = 0;
    bool clamped = false;
    if (monitor_workarea(wx, wy, ww, wh)) {
      frame_insets(left, right, top, bottom);
      const int max_w = ww - left - right;
      clamped = max_w > 0 && allocated + 2 >= max_w;
    }
    if (!clamped) width = layout_width_;
  }
  int tape_w = settings_.paned_basic;
  if (settings_.faceplate == 1) tape_w = settings_.paned_sci;
  else if (settings_.faceplate == 2) tape_w = settings_.paned_prog;
  else if (settings_.faceplate == 3) tape_w = settings_.paned_rpn;
  else if (settings_.faceplate == 4) tape_w = settings_.paned_prog_rpn;
  const int min_tape = 240;
  const int min_calc = face_min_width(settings_.faceplate);
  if (tape_w < min_tape) tape_w = min_tape;
  if (width - tape_w < min_calc) tape_w = std::max(min_tape, width - min_calc);
  if (tape_w > width - 160) tape_w = std::max(min_tape, width - 160);
  const int pos = std::max(160, width - tape_w);
  paned_seen_width_ = allocated >= 400 ? allocated : width;
  updating_ = true;
  paned_.set_position(pos);
  updating_ = false;
}

void MainWindow::refit() {
  sync_min_size();
  int width = settings_.width;
  int height = settings_.height;
  const int min_w = window_min_width(settings_.faceplate, settings_.show_tape);
  if (width < min_w) width = min_w;
  const int min_h = (in_prog_face() && settings_.show_bits) ? 560 : 480;
  if (height < min_h) height = min_h;
  set_default_size(width, height);
  resize(width, height);
  if (get_window()) get_window()->resize(width, height);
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
  int tab_label_criticals = 0;
  const guint gtk_handler = g_log_set_handler(
      "Gtk", static_cast<GLogLevelFlags>(G_LOG_LEVEL_CRITICAL | G_LOG_LEVEL_WARNING),
      [](const gchar* domain, GLogLevelFlags level, const gchar* message, gpointer data) {
        if (message && std::string(message).find("gtk_notebook_set_tab_label") != std::string::npos) {
          ++*static_cast<int*>(data);
        }
        g_log_default_handler(domain, level, message, nullptr);
      },
      &tab_label_criticals);
  const int opened = get_allocated_width();
  if (opened < 420 || opened > 560) {
    why = "fresh window is " + std::to_string(opened) + " wide; it should hug the calculator";
    return false;
  }
  settings_.width = 800;
  settings_.height = 600;
  auto pump = [this] {
    for (int round = 0; round < 3; ++round) {
      queue_resize();
      check_resize();
      for (int i = 0; i < 20 && Gtk::Main::events_pending(); ++i) Gtk::Main::iteration(false);
    }
    check_resize();
  };
  refit();
  pump();
  const bool tape_in_tree = paned_.get_parent() == &root_ && notebook_.get_mapped();
  if (tape_in_tree || settings_.show_tape) {
    why = "paper tape is visible without a saved preference";
    return false;
  }
  if (mi_tape_ && mi_tape_->get_active()) {
    why = "Paper Tape is checked without a saved preference";
    return false;
  }
  if (settings_.theme != 0) {
    why = "fresh launch is not Classic Dark";
    return false;
  }
  struct Case {
    int face;
    int bits;
    bool show_bits;
    const char* name;
  };
  const Case cases[] = {
      {0, 64, false, "basic"},
      {1, 64, false, "scientific"},
      {2, 64, false, "programmer"},
      {2, 64, true, "programmer-bits"},
      {2, 8, true, "programmer-byte"},
      {3, 64, false, "rpn"},
      {4, 64, false, "programmer-rpn"},
      {4, 64, true, "programmer-rpn-bits"},
  };
  set_show_tape(true);
  settings_.width = 800;
  settings_.height = 600;
  refit();
  pump();
  if (!mi_tape_ || !mi_tape_->get_active() || paned_.get_parent() != &root_ || !notebook_.get_mapped()) {
    why = "Paper Tape did not turn on";
    return false;
  }
  for (const Case& item : cases) {
    set_face(item.face);
    if (programmer_face(item.face) && prog_) {
      set_prog_width(item.bits);
      settings_.show_bits = item.show_bits;
      prog_->set_show_bits(item.show_bits);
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
                        widget_inside(*this, lcd_, "display", why) &&
                        widget_inside(*this, status_frame_, "status", why) &&
                        widget_inside(*this, menu_, "menu", why) &&
                        (!in_prog_face() || !prog_ || widget_inside(*this, *prog_, "programmer", why));
    if (notebook_.get_show_tabs()) {
      why = std::string(item.name) + ": tape tab strip is visible";
      return false;
    }
    if (paned_.get_parent() != &root_ || !notebook_.get_mapped()) {
      why = std::string(item.name) + ": paper tape is not showing";
      return false;
    }
    const int tape_w = allocated_w - paned_.get_position();
    if (tape_w < 240) {
      why = std::string(item.name) + ": paper tape is " + std::to_string(tape_w) + " px wide";
      return false;
    }
    const bool prog_menu = programmer_face(item.face);
    auto shown = [](Gtk::Widget* widget) { return widget && widget->get_visible(); };
    if (shown(mi_hex_) != prog_menu || shown(mi_bin_) != prog_menu || shown(mi_byte_) != prog_menu ||
        shown(mi_qword_) != prog_menu || shown(mode_base_sep_) != prog_menu ||
        shown(mode_width_sep_) != prog_menu) {
      why = std::string(item.name) + ": programmer Mode items have the wrong visibility";
      return false;
    }
    if ((mi_float_ && mi_float_->get_sensitive()) != prog_menu ||
        (mi_ascii_ && mi_ascii_->get_sensitive()) != (item.face == 2) ||
        (mi_fields_ && mi_fields_->get_sensitive()) != (item.face == 2)) {
      why = std::string(item.name) + ": Tools items have the wrong sensitivity";
      return false;
    }
    if (shown(mi_rpn_unl_) != (item.face == 3 || item.face == 4)) {
      why = std::string(item.name) + ": Unlimited Stack has the wrong visibility";
      return false;
    }
    if (shown(mi_signed_) != (item.face == 4) || shown(mi_unsigned_) != (item.face == 4)) {
      why = std::string(item.name) + ": signedness Mode items have the wrong visibility";
      return false;
    }
    if (!prog_menu) {
      const int base = settings_.prog_base;
      const int bits = settings_.word_bits;
      const int face = settings_.faceplate;
      set_prog_base(base == 16 ? 10 : 16);
      set_prog_width(bits == 64 ? 8 : 64);
      open_tool("float");
      if (settings_.prog_base != base || settings_.word_bits != bits || settings_.faceplate != face ||
          (float_win_ && float_win_->get_visible())) {
        why = std::string(item.name) + ": programmer commands ran outside Programmer";
        return false;
      }
    }
    if (!placed) {
      why = std::string(item.name) + ": " + why;
      return false;
    }
  }
  set_face(2);
  set_prog_base(16);
  if (!prog_ || prog_->base() != 16 || settings_.prog_base != 16) {
    why = "hex readout did not select base 16";
    return false;
  }
  set_prog_base(8);
  if (prog_->base() != 8 || settings_.prog_base != 8) {
    why = "octal readout did not select base 8";
    return false;
  }
  set_prog_base(2);
  if (prog_->base() != 2) {
    why = "binary readout did not select base 2";
    return false;
  }
  set_prog_base(10);
  if (prog_->base() != 10) {
    why = "decimal readout did not select base 10";
    return false;
  }
  std::cerr << "base-switch ok\n";
  for (const char* tool : {"float", "ascii", "fields"}) {
    open_tool(tool);
    pump();
    Gtk::Window* dialog = nullptr;
    if (std::string(tool) == "float") dialog = float_win_.get();
    else if (std::string(tool) == "ascii") dialog = ascii_win_.get();
    else dialog = field_win_.get();
    if (!dialog || !dialog->get_visible()) {
      why = std::string(tool) + " tool window did not open";
      return false;
    }
    Gtk::Requisition tmin;
    Gtk::Requisition tnat;
    dialog->get_preferred_size(tmin, tnat);
    const int tw = dialog->get_allocated_width();
    const int th = dialog->get_allocated_height();
    std::cerr << "tool " << tool << " min=" << tmin.width << "x" << tmin.height << " natural=" << tnat.width << "x"
              << tnat.height << " allocated=" << tw << "x" << th << "\n";
    if (tmin.width > 800 || tmin.height > 600 || tnat.width > 800 || tnat.height > 600 || tw > 800 || th > 600) {
      std::ostringstream out;
      out << tool << " tool does not fit 800x600: natural " << tnat.width << "x" << tnat.height << " allocated " << tw
          << "x" << th;
      why = out.str();
      return false;
    }
  }
  settings_.width = 800;
  settings_.height = 600;
  set_face(0);
  refit();
  pump();
  set_show_tape(false);
  pump();
  pump();
  if (mi_tape_->get_active() || paned_.get_parent() == &root_ || notebook_.get_mapped()) {
    why = "Paper Tape did not turn off";
    return false;
  }
  for (int i = 0; i < 12 && get_allocated_width() > 560; ++i) pump();
  const int tightened = get_allocated_width();
  if (tightened > 560) {
    why = "hiding the tape left the window " + std::to_string(tightened) + " wide";
    return false;
  }
  if (tightened > 500) {
    why = "hiding the tape did not restore the face width, window is " + std::to_string(tightened);
    return false;
  }
  {
    int kx = 0;
    int ky = 0;
    if (stack_.translate_coordinates(*this, 0, 0, kx, ky)) {
      const int gap = get_allocated_width() - (kx + stack_.get_allocated_width());
      if (gap > 28) {
        why = "calculator face leaves " + std::to_string(gap) + " px empty on the right";
        return false;
      }
    }
  }
  settings_.width = 800;
  settings_.height = 600;
  refit();
  pump();
  for (const Case& item : cases) {
    set_face(item.face);
    if (programmer_face(item.face) && prog_) {
      set_prog_width(item.bits);
      settings_.show_bits = item.show_bits;
      prog_->set_show_bits(item.show_bits);
    }
    refit();
    pump();
    Gtk::Requisition minimum;
    Gtk::Requisition natural;
    root_.get_preferred_size(minimum, natural);
    const int allocated_w = get_allocated_width();
    const int allocated_h = get_allocated_height();
    std::cerr << "tape-off " << item.name << " min=" << minimum.width << "x" << minimum.height
              << " natural=" << natural.width << "x" << natural.height << " allocated=" << allocated_w << "x"
              << allocated_h << "\n";
    if (natural.width > 800 || natural.height > 600 || allocated_w > 800 || allocated_h > 600 || minimum.width > 800 ||
        minimum.height > 600) {
      std::ostringstream out;
      out << "tape-off " << item.name << " does not fit 800x600: min " << minimum.width << "x" << minimum.height
          << " natural " << natural.width << "x" << natural.height << " allocated " << allocated_w << "x"
          << allocated_h;
      why = out.str();
      return false;
    }
    if (paned_.get_parent() == &root_ || notebook_.get_mapped()) {
      why = std::string("tape-off ") + item.name + ": paper tape is showing";
      return false;
    }
    if (!widget_inside(*this, stack_, "keypad", why) || !widget_inside(*this, lcd_, "display", why)) {
      why = std::string("tape-off ") + item.name + ": " + why;
      return false;
    }
  }
  set_face(0);
  for (int theme = 0; theme <= 2; ++theme) {
    set_theme_choice(theme);
    refit();
    pump();
    Gtk::Requisition minimum;
    Gtk::Requisition natural;
    root_.get_preferred_size(minimum, natural);
    const int allocated_w = get_allocated_width();
    const int allocated_h = get_allocated_height();
    std::cerr << "theme " << theme << " min=" << minimum.width << "x" << minimum.height
              << " natural=" << natural.width << "x" << natural.height << " allocated=" << allocated_w << "x"
              << allocated_h << "\n";
    if (natural.width > 800 || natural.height > 600 || allocated_w > 800 || allocated_h > 600 ||
        minimum.width > 800 || minimum.height > 600) {
      why = "theme " + std::to_string(theme) + " does not fit 800x600";
      return false;
    }
    if (!widget_inside(*this, stack_, "keypad", why) || !widget_inside(*this, lcd_, "display", why)) {
      why = "theme " + std::to_string(theme) + ": " + why;
      return false;
    }
  }
  set_theme_choice(0);
  const int css_adds = theme_css_provider_adds();
  set_theme_choice(1);
  set_theme_choice(2);
  set_theme_choice(0);
  install_theme_css();
  if (theme_css_provider_adds() != css_adds || css_adds != 1) {
    why = "theme CSS provider was installed " + std::to_string(theme_css_provider_adds()) + " times";
    return false;
  }
  set_face(2);
  pump();
  if (!prog_) {
    why = "programmer face missing";
    return false;
  }
  prog_->set_show_bits(false);
  pump();
  // Drive the same toggle the Show bits button uses.
  prog_->press_show_bits();
  pump();
  if (!prog_->show_bits() || !prog_->bit_frame().get_visible() || !prog_->bit_frame().get_mapped()) {
    why = "Show bits did not open the bit grid";
    return false;
  }
  prog_->set_show_bits(false);
  settings_.prog_base = 10;
  set_prog_base(10);
  updating_ = true;
  entry_.set_text("255");
  updating_ = false;
  set_prog_base(16);
  if (entry_.get_text() != "FF") {
    why = "decimal 255 did not become FF, entry is " + entry_.get_text();
    return false;
  }
  set_prog_base(2);
  if (entry_.get_text() != "11111111") {
    why = "FF did not become 11111111, entry is " + entry_.get_text();
    return false;
  }
  set_prog_base(8);
  if (entry_.get_text() != "377") {
    why = "binary 255 did not become 377, entry is " + entry_.get_text();
    return false;
  }
  set_prog_base(10);
  if (entry_.get_text() != "255") {
    why = "octal 377 did not become 255, entry is " + entry_.get_text();
    return false;
  }
  set_face(0);
  tape().clear();
  editing_ = -1;
  entry_.set_text("2+2");
  commit_entry();
  for (int i = 0; i < 40 && (calc_pending_ || tape().lines.empty() || !tape().lines.back().result.ok()); ++i) {
    pump();
  }
  insert_text("+");
  if (entry_.get_text() != "ans +") {
    why = "operator after equals did not continue from ans, entry is " + entry_.get_text();
    return false;
  }
  insert_text("3");
  commit_entry();
  for (int i = 0; i < 40 && (calc_pending_ || tape().lines.size() < 2 || !tape().lines.back().result.ok()); ++i) {
    pump();
  }
  if (tape().lines.size() < 2 || tape().lines.back().result.format(false, 20) != "7") {
    why = "ans + 3 did not make 7";
    return false;
  }
  entry_.set_text("2+2");
  commit_entry();
  for (int i = 0; i < 40 && calc_pending_; ++i) pump();
  insert_text("9");
  if (entry_.get_text() != "9") {
    why = "digit after equals did not start fresh, entry is " + entry_.get_text();
    return false;
  }
  entry_.set_text("");
  commit_entry();
  if (!entry_.get_text().empty()) {
    why = "repeating equals changed the entry";
    return false;
  }
  for (int i = 0; i < 200 && (calc_pending_ || tape().lines.size() < 4 || !tape().lines.back().result.ok()); ++i) {
    pump();
  }
  if (tape().lines.size() < 4 || tape().lines.back().result.format(false, 20) != "6") {
    why = "second Enter did not repeat 2+2, result is " +
          (tape().lines.empty() ? std::string("(empty)") : tape().lines.back().result.format(false, 20));
    return false;
  }
  entry_.set_text("0.1+0.2");
  commit_entry();
  for (int i = 0; i < 200 && (calc_pending_ || tape().lines.empty() || tape().lines.back().input != "0.1+0.2" ||
                              !tape().lines.back().result.ok());
       ++i) {
    pump();
  }
  entry_.set_text("");
  commit_entry();
  for (int i = 0; i < 200 && (calc_pending_ || tape().lines.empty() || !tape().lines.back().result.ok() ||
                              tape().lines.back().result.format(false, 20) != "0.5");
       ++i) {
    pump();
  }
  if (tape().lines.empty() || tape().lines.back().result.format(false, 20) != "0.5") {
    why = "second Enter after 0.1+0.2 did not make 0.5";
    return false;
  }
  set_face(2);
  set_prog_width(8);
  set_prog_base(10);
  updating_ = true;
  entry_.set_text("300");
  updating_ = false;
  set_prog_base(16);
  if (entry_.get_text() != "12C") {
    why = "BYTE 300 did not become 12C, entry is " + entry_.get_text();
    return false;
  }
  set_prog_base(10);
  settings_.show_bits = true;
  if (prog_) prog_->set_show_bits(true);
  sync_min_size();
  resize(420, 560);
  pump();
  if (get_allocated_height() + 1 < 560) {
    why = "programmer bits minimum height stayed " + std::to_string(get_allocated_height());
    return false;
  }
  if (!widget_inside(*this, stack_, "keypad", why)) {
    why = "programmer bits keypad: " + why;
    return false;
  }
  settings_.show_bits = false;
  if (prog_) prog_->set_show_bits(false);
  set_face(0);
  sync_min_size();

  auto wait_ok = [this, &pump](int lines) {
    for (int i = 0; i < 200 && (calc_pending_ || static_cast<int>(tape().lines.size()) < lines ||
                                tape().lines.empty() || !tape().lines.back().result.ok());
         ++i) {
      pump();
    }
  };

  set_face(0);
  tape().clear();
  editing_ = -1;
  entry_.set_text("");
  insert_text("7");
  pump();
  int sel_lo = 0;
  int sel_hi = 0;
  if (entry_.get_selection_bounds(sel_lo, sel_hi) && sel_lo != sel_hi) {
    why = "keypad insert left the entry selected";
    return false;
  }
  insert_text("8");
  if (entry_.get_text() != "78") {
    why = "second keypad digit did not append, entry is " + entry_.get_text();
    return false;
  }

  entry_.set_text("2^3");
  commit_entry();
  wait_ok(1);
  insert_text("^");
  if (entry_.get_text() != "ans ^") {
    why = "caret after equals did not continue from ans, entry is " + entry_.get_text();
    return false;
  }
  entry_.set_text("");
  tape().clear();
  entry_.set_text("2^3");
  commit_entry();
  wait_ok(1);
  commit_entry();
  wait_ok(2);
  if (tape().lines.size() < 2 || tape().lines.back().result.format(false, 20) != "512") {
    why = "second Enter after 2^3 did not make 512";
    return false;
  }

  set_face(2);
  set_prog_width(64);
  set_prog_base(10);
  tape().clear();
  entry_.set_text("255 AND 15");
  commit_entry();
  wait_ok(1);
  insert_text(" AND ");
  if (entry_.get_text() != "ans AND ") {
    why = "AND after equals did not continue from ans, entry is " + entry_.get_text();
    return false;
  }
  set_prog_width(8);
  entry_.set_text("300");
  refresh_preview();
  pump();
  if (lcd_.result_text() != "44") {
    why = "BYTE preview LCD is " + lcd_.result_text() + ", expected 44";
    return false;
  }
  open_tool("fields");
  pump();
  set_prog_width(64);
  sync_tools();
  pump();
  if (!field_win_ || field_win_->row_count() != 8) {
    why = "Bitfield Editor did not open with 64-bit default fields";
    return false;
  }
  if (field_win_) field_win_->hide();

  set_face(1);
  tape().clear();
  entry_.set_text("5");
  entry_.set_position(static_cast<int>(entry_.get_text().size()));
  insert_text("!");
  if (entry_.get_text() != "5!") {
    why = "n! did not apply to the operand, entry is " + entry_.get_text();
    return false;
  }
  entry_.set_text("2+3");
  entry_.set_position(static_cast<int>(entry_.get_text().size()));
  on_action("square");
  if (entry_.get_text() != "(2+3)^2") {
    why = "x^2 did not wrap the current expression, entry is " + entry_.get_text();
    return false;
  }
  commit_entry();
  wait_ok(1);
  if (tape().lines.empty() || tape().lines.back().result.format(false, 20) != "25") {
    why = "x^2 of 2+3 did not make 25";
    return false;
  }
  entry_.set_text("5");
  entry_.set_position(static_cast<int>(entry_.get_text().size()));
  on_action("square");
  if (entry_.get_text() != "5^2") {
    why = "x^2 of 5 changed the simple form, entry is " + entry_.get_text();
    return false;
  }
  entry_.set_text("2+3");
  entry_.set_position(static_cast<int>(entry_.get_text().size()));
  on_action("reciprocal");
  commit_entry();
  wait_ok(2);
  if (tape().lines.size() < 2 || tape().lines.back().result.format(false, 20) != "0.2") {
    why = "1/x of 2+3 did not make 0.2";
    return false;
  }

  set_face(0);
  settings_.group_digits = true;
  settings_.digits = 20;
  tape().clear();
  entry_.set_text("1234567+1");
  commit_entry();
  wait_ok(1);
  pump();
  if (lcd_.result_text() != "1,234,568") {
    why = "LCD result ignored digit grouping, shown " + lcd_.result_text();
    return false;
  }
  tape().clear();
  entry_.set_text("2^1000");
  commit_entry();
  wait_ok(1);
  pump();
  if (tape().lines.empty() || tape().lines.back().result.format(false, 20).size() < 300) {
    why = "2^1000 did not stay an exact wide integer";
    return false;
  }
  lcd_.set_digits(settings_.digits);
  set_face(0);
  sync_min_size();

  // Finding 1: ordinary clipboard text pastes; smart paste still rewrites money.
  set_face(0);
  tape().clear();
  entry_.set_text("");
  Gtk::Clipboard::get()->set_text("42");
  paste_clipboard();
  pump();
  if (entry_.get_text() != "42") {
    why = "ordinary paste did not insert 42, entry is " + entry_.get_text();
    return false;
  }
  entry_.set_text("");
  Gtk::Clipboard::get()->set_text("2+3");
  paste_clipboard();
  pump();
  if (entry_.get_text() != "2+3") {
    why = "expression paste did not insert 2+3, entry is " + entry_.get_text();
    return false;
  }
  entry_.set_text("");
  Gtk::Clipboard::get()->set_text("$1,234.56");
  paste_clipboard();
  pump();
  if (entry_.get_text() != "1234.56") {
    why = "smart paste lost grouped currency, entry is " + entry_.get_text();
    return false;
  }

  // Finding 2: leading unary minus wraps before x^2 and 1/x.
  set_face(1);
  tape().clear();
  entry_.set_text("-3");
  entry_.set_position(static_cast<int>(entry_.get_text().size()));
  on_action("square");
  if (entry_.get_text() != "(-3)^2") {
    why = "x^2 of -3 did not wrap, entry is " + entry_.get_text();
    return false;
  }
  commit_entry();
  wait_ok(1);
  if (tape().lines.empty() || tape().lines.back().result.format(false, 20) != "9") {
    why = "(-3)^2 did not make 9";
    return false;
  }
  entry_.set_text("-3");
  entry_.set_position(static_cast<int>(entry_.get_text().size()));
  on_action("reciprocal");
  if (entry_.get_text() != "(-3)^(-1)") {
    why = "1/x of -3 did not wrap, entry is " + entry_.get_text();
    return false;
  }

  // Finding 3: keypad word operators keep a trailing space after equals.
  set_face(2);
  set_prog_width(64);
  set_prog_base(10);
  tape().clear();
  entry_.set_text("15");
  commit_entry();
  wait_ok(1);
  insert_text(" OR ");
  if (entry_.get_text() != "ans OR ") {
    why = "OR after equals lost the trailing space, entry is " + entry_.get_text();
    return false;
  }
  insert_text("15");
  if (entry_.get_text() != "ans OR 15") {
    why = "typing after OR jammed the operand, entry is " + entry_.get_text();
    return false;
  }
  commit_entry();
  wait_ok(2);
  if (tape().lines.size() < 2 || tape().lines.back().result.format(false, 20) != "15") {
    why = "ans OR 15 did not make 15";
    return false;
  }
  tape().clear();
  entry_.set_text("15");
  commit_entry();
  wait_ok(1);
  insert_text(" XOR ");
  insert_text("15");
  if (entry_.get_text() != "ans XOR 15") {
    why = "XOR after equals jammed the operand, entry is " + entry_.get_text();
    return false;
  }
  tape().clear();
  entry_.set_text("15");
  commit_entry();
  wait_ok(1);
  insert_text(" mod ");
  insert_text("15");
  if (entry_.get_text() != "ans mod 15") {
    why = "MOD after equals jammed the operand, entry is " + entry_.get_text();
    return false;
  }

  // Finding 4: keyboard << and word operators continue from ans, HEX A stays a digit.
  tape().clear();
  entry_.set_text("8");
  commit_entry();
  wait_ok(1);
  continue_ans_ = true;
  entry_.set_text("<<");
  continue_typed_ans();
  if (entry_.get_text() != "ans <<") {
    why = "keyboard << after equals did not continue from ans, entry is " + entry_.get_text();
    return false;
  }
  tape().clear();
  entry_.set_text("15");
  commit_entry();
  wait_ok(1);
  continue_ans_ = true;
  entry_.set_text("AND");
  continue_typed_ans();
  if (entry_.get_text() != "ans AND ") {
    why = "keyboard AND after equals did not continue from ans, entry is " + entry_.get_text();
    return false;
  }
  set_prog_base(16);
  tape().clear();
  entry_.set_text("A");
  commit_entry();
  wait_ok(1);
  continue_ans_ = true;
  entry_.set_text("A");
  continue_typed_ans();
  if (entry_.get_text() != "A") {
    why = "HEX A after equals was treated as AND, entry is " + entry_.get_text();
    return false;
  }
  set_prog_base(10);

  // Finding 5: postfix keys after equals apply to ans.
  set_face(1);
  tape().clear();
  entry_.set_text("5");
  commit_entry();
  wait_ok(1);
  on_action("square");
  if (entry_.get_text() != "ans^2") {
    why = "x^2 after equals did not apply to ans, entry is " + entry_.get_text();
    return false;
  }
  commit_entry();
  wait_ok(2);
  if (tape().lines.size() < 2 || tape().lines.back().result.format(false, 20) != "25") {
    why = "ans^2 after 5 did not make 25";
    return false;
  }
  tape().clear();
  entry_.set_text("4");
  commit_entry();
  wait_ok(1);
  on_action("reciprocal");
  if (entry_.get_text() != "ans^(-1)") {
    why = "1/x after equals did not apply to ans, entry is " + entry_.get_text();
    return false;
  }
  tape().clear();
  entry_.set_text("5");
  commit_entry();
  wait_ok(1);
  insert_text("!");
  if (entry_.get_text() != "ans!") {
    why = "n! after equals did not apply to ans, entry is " + entry_.get_text();
    return false;
  }
  set_face(2);
  tape().clear();
  entry_.set_text("15");
  commit_entry();
  wait_ok(1);
  insert_text("NOT ");
  if (entry_.get_text() != "NOT ans") {
    why = "NOT after equals did not apply to ans, entry is " + entry_.get_text();
    return false;
  }

  // Finding 6: Character Table uses the full QWORD, not the low 32 bits.
  set_face(2);
  set_prog_width(64);
  set_prog_base(10);
  tape().clear();
  entry_.set_text("4294967361");
  commit_entry();
  wait_ok(1);
  open_tool("ascii");
  pump();
  if (!ascii_win_ || ascii_win_->info_text().find("U+0041") != Glib::ustring::npos ||
      ascii_win_->code_text() == "65") {
    why = "Character Table truncated QWORD 4294967361 to U+0041";
    return false;
  }
  if (ascii_win_->info_text().find("Unicode") == Glib::ustring::npos) {
    why = "Character Table did not report the QWORD value as out of Unicode range, info is " +
          ascii_win_->info_text();
    return false;
  }
  if (ascii_win_) ascii_win_->hide();

  // Findings 7-9: QWORD rows fit, custom fields survive width changes, Add validates bits.
  set_prog_width(8);
  open_tool("fields");
  pump();
  if (!field_win_) {
    why = "Bitfield Editor did not open";
    return false;
  }
  if (!field_win_->try_add_field("nibble", 0, 3)) {
    why = "valid BYTE field nibble 0:3 was rejected";
    return false;
  }
  if (field_win_->try_add_field("too-wide", 0, 8)) {
    why = "BYTE Add accepted bit 8";
    return false;
  }
  if (field_win_->hint_text().find("0 and 7") == Glib::ustring::npos) {
    why = "out-of-range Add did not explain the BYTE limits, hint is " + field_win_->hint_text();
    return false;
  }
  set_prog_width(64);
  sync_tools();
  pump();
  if (field_win_->row_count() < 9) {
    why = "QWORD width dropped the custom nibble field";
    return false;
  }
  bool saw_nibble = false;
  bool saw_byte7 = false;
  for (int i = 0; i < field_win_->row_count(); ++i) {
    std::string name;
    int lo = 0;
    int hi = 0;
    if (!field_win_->field_at(i, name, lo, hi)) continue;
    if (name == "nibble" && lo == 0 && hi == 3) saw_nibble = true;
    if (name == "byte7" && lo == 56 && hi == 63) saw_byte7 = true;
  }
  if (!saw_nibble || !saw_byte7) {
    why = "QWORD Bitfield Editor lost nibble or byte7";
    return false;
  }
  if (!field_win_->rows_fit()) {
    why = "Bitfield Editor still needs scrolling to see every QWORD row";
    return false;
  }
  if (field_win_->try_add_field("too-wide", 60, 64)) {
    why = "QWORD Add accepted bit 64";
    return false;
  }
  set_prog_width(8);
  sync_tools();
  pump();
  saw_nibble = false;
  int defaults = 0;
  for (int i = 0; i < field_win_->row_count(); ++i) {
    std::string name;
    int lo = 0;
    int hi = 0;
    if (!field_win_->field_at(i, name, lo, hi)) continue;
    if (name == "nibble" && lo == 0 && hi == 3) saw_nibble = true;
    if (name.compare(0, 4, "byte") == 0) ++defaults;
  }
  if (!saw_nibble || defaults != 1 || field_win_->row_count() != 2) {
    why = "BYTE width did not keep nibble beside a single default byte row";
    return false;
  }
  if (field_win_) field_win_->hide();

  // Finding 1: smart paste replaces the current selection.
  set_face(0);
  tape().clear();
  entry_.set_text("99");
  entry_.select_region(0, 2);
  Gtk::Clipboard::get()->set_text("$1,234.56");
  paste_clipboard();
  pump();
  if (entry_.get_text() != "1234.56") {
    why = "smart paste kept the selection, entry is " + entry_.get_text();
    return false;
  }

  // Finding 3: ordinary paste drops a trailing newline.
  entry_.set_text("");
  Gtk::Clipboard::get()->set_text("42\n");
  paste_clipboard();
  pump();
  if (entry_.get_text() != "42") {
    why = "ordinary paste kept a trailing newline, entry is " + entry_.get_text();
    return false;
  }

  // Thin space and narrow no-break space are thousands separators.
  set_face(0);
  entry_.set_text("");
  Gtk::Clipboard::get()->set_text("1\xE2\x80\x89" "234");
  paste_clipboard();
  pump();
  if (entry_.get_text() != "1234") {
    why = "thin-space paste did not become 1234, entry is " + entry_.get_text();
    return false;
  }
  entry_.set_text("");
  Gtk::Clipboard::get()->set_text("1\xE2\x80\xAF" "234");
  paste_clipboard();
  pump();
  if (entry_.get_text() != "1234") {
    why = "narrow NBSP paste did not become 1234, entry is " + entry_.get_text();
    return false;
  }

  // Finding 5: HEX does not rewrite currency into a decimal token.
  set_face(2);
  set_prog_base(16);
  entry_.set_text("");
  Gtk::Clipboard::get()->set_text("$1,234.56");
  paste_clipboard();
  pump();
  if (entry_.get_text().find('.') != Glib::ustring::npos || entry_.get_text() == "1234.56") {
    why = "HEX smart paste inserted a decimal, entry is " + entry_.get_text();
    return false;
  }
  set_prog_base(10);

  // Finding 6: Character Table names a negative signed value.
  set_prog_width(8);
  settings_.word_signed = true;
  if (prog_) prog_->set_signed(true);
  tape().clear();
  entry_.set_text("-1");
  commit_entry();
  wait_ok(1);
  open_tool("ascii");
  pump();
  if (!ascii_win_ || ascii_win_->info_text().find("Negative signed value") == Glib::ustring::npos) {
    why = "Character Table did not name signed -1, info is " +
          (ascii_win_ ? ascii_win_->info_text() : Glib::ustring("(closed)"));
    return false;
  }
  if (ascii_win_) ascii_win_->hide();

  // Finding 7: Bitfield Editor shows the signed BYTE value.
  open_tool("fields");
  pump();
  std::string field_value;
  if (!field_win_ || !field_win_->value_text(0, field_value) || field_value.find("-1") == std::string::npos) {
    why = "Signed BYTE Bitfield Editor did not show -1, value is " + field_value;
    return false;
  }
  settings_.word_signed = false;
  if (prog_) prog_->set_signed(false);
  sync_tools();
  pump();
  field_value.clear();
  if (!field_win_->value_text(0, field_value) || field_value.find("255") == std::string::npos) {
    why = "Unsigned BYTE Bitfield Editor did not show 255, value is " + field_value;
    return false;
  }
  if (field_win_) field_win_->hide();

  // A float64 subnormal has a huge exact decimal; the inspector must stay compact.
  set_face(2);
  set_prog_width(64);
  set_prog_base(16);
  tape().clear();
  entry_.set_text("116C2");
  commit_entry();
  wait_ok(1);
  open_tool("float");
  pump();
  if (!float_win_ || !float_win_->get_visible()) {
    why = "Float Inspector did not open for a subnormal";
    return false;
  }
  float_win_->set_float64(true);
  pump();
  {
    Gtk::Requisition tmin;
    Gtk::Requisition tnat;
    float_win_->get_preferred_size(tmin, tnat);
    const int tw = float_win_->get_allocated_width();
    const int th = float_win_->get_allocated_height();
    std::cerr << "float-subnormal min=" << tmin.width << "x" << tmin.height << " natural=" << tnat.width << "x"
              << tnat.height << " allocated=" << tw << "x" << th << "\n";
    if (tmin.width > 650 || tnat.width > 650 || tw > 650 || tmin.height > 550 || tnat.height > 550 || th > 550) {
      why = "Float Inspector grew too large on a subnormal: natural " + std::to_string(tnat.width) + "x" +
            std::to_string(tnat.height) + " allocated " + std::to_string(tw) + "x" + std::to_string(th);
      float_win_->hide();
      return false;
    }
  }
  float_win_->hide();
  set_prog_base(10);

  // Findings 15-16: postfix keys need a value, and x^2 ignores a trailing operator.
  set_face(1);
  tape().clear();
  entry_.set_text("1/0");
  commit_entry();
  for (int i = 0; i < 80 && (calc_pending_ || tape().lines.empty()); ++i) pump();
  entry_.set_text("");
  on_action("square");
  if (!entry_.get_text().empty()) {
    why = "x^2 after an error inserted " + entry_.get_text();
    return false;
  }
  on_action("reciprocal");
  if (!entry_.get_text().empty()) {
    why = "1/x after an error inserted " + entry_.get_text();
    return false;
  }
  insert_text("!");
  if (!entry_.get_text().empty()) {
    why = "n! after an error inserted " + entry_.get_text();
    return false;
  }
  set_face(2);
  insert_text("NOT ");
  if (!entry_.get_text().empty()) {
    why = "NOT after an error inserted " + entry_.get_text();
    return false;
  }
  set_face(1);
  tape().clear();
  entry_.set_text("");
  on_action("square");
  if (!entry_.get_text().empty()) {
    why = "x^2 on an empty entry inserted " + entry_.get_text();
    return false;
  }
  entry_.set_text("2+");
  entry_.set_position(2);
  on_action("square");
  if (entry_.get_text() != "2+") {
    why = "x^2 wrapped a trailing operator, entry is " + entry_.get_text();
    return false;
  }
  on_action("reciprocal");
  if (entry_.get_text() != "2+") {
    why = "1/x wrapped a trailing operator, entry is " + entry_.get_text();
    return false;
  }

  // Round 3: per-tab undo, programmer width history, NOT 0 typing, RPN undo sync.
  set_face(0);
  while (docs_.size() > 1) close_tape_tab();
  tape().clear();
  doc().undo.clear();
  doc().redo.clear();
  entry_.set_text("2+2");
  commit_entry();
  wait_ok(1);
  new_tape_tab();
  pump();
  undo_tape();
  if (!tape().lines.empty()) {
    why = "Undo on a fresh tape pulled another tab's lines";
    return false;
  }
  notebook_.set_current_page(0);
  pump();
  wait_ok(1);
  if (tape().lines.empty() || tape().lines.back().result.format(false, 20) != "4") {
    why = "Tape 1 lost 2+2 after switching back";
    return false;
  }
  notebook_.set_current_page(1);
  pump();
  close_tape_tab();

  set_face(2);
  set_prog_width(8);
  set_prog_base(10);
  tape().clear();
  doc().undo.clear();
  entry_.set_text("NOT 0");
  commit_entry();
  wait_ok(1);
  entry_.set_text("1 shl 8");
  commit_entry();
  wait_ok(2);
  if (tape().lines.size() < 2 || tape().lines[0].result.format(false, 20) != "255" ||
      tape().lines[1].result.format(false, 20) != "0") {
    why = "BYTE NOT 0 / 1 shl 8 did not store 255 and 0";
    return false;
  }
  set_prog_width(64);
  entry_.set_text("1+1");
  commit_entry();
  wait_ok(3);
  if (tape().lines[0].result.format(false, 20) != "255" || tape().lines[1].result.format(false, 20) != "0") {
    why = "QWORD recalc rewrote earlier BYTE results";
    return false;
  }
  set_prog_width(64);
  tape().clear();
  entry_.set_text("NOT 0");
  commit_entry();
  wait_ok(1);
  entry_.set_text("1 shl 8");
  commit_entry();
  wait_ok(2);
  set_face(0);
  begin_edit(0);
  commit_entry();
  wait_ok(2);
  if (!tape().lines[0].programmer || !tape().lines[0].error.empty()) {
    why = "editing a Programmer NOT 0 line in Basic dropped word size, " + tape().lines[0].error;
    return false;
  }
  begin_edit(1);
  commit_entry();
  wait_ok(2);
  if (!tape().lines[1].programmer || tape().lines[1].result.format(false, 20) != "256") {
    why = "editing a Programmer shift in Basic dropped wrapping, result is " +
          (tape().lines[1].error.empty() ? tape().lines[1].result.format(false, 20) : tape().lines[1].error);
    return false;
  }

  set_face(2);
  set_prog_width(64);
  tape().clear();
  entry_.set_text("8");
  commit_entry();
  wait_ok(1);
  continue_ans_ = true;
  entry_.set_text("NOT 0");
  continue_typed_ans();
  if (entry_.get_text() != "NOT 0") {
    why = "typed NOT 0 became " + entry_.get_text();
    return false;
  }
  commit_entry();
  wait_ok(2);
  if (tape().lines.back().input.find("ans") != std::string::npos || !tape().lines.back().error.empty()) {
    why = "NOT 0 after a Programmer result failed, " + tape().lines.back().error;
    return false;
  }

  set_face(3);
  tape().clear();
  doc().undo.clear();
  doc().redo.clear();
  doc().rpn_undo.clear();
  doc().rpn_redo.clear();
  doc().rpn_tape_undo.clear();
  doc().rpn_tape_redo.clear();
  rpn_ = RpnEngine{};
  apply_rpn_settings();
  rpn_command("rpn-3");
  rpn_command("rpn-enter");
  rpn_command("rpn-4");
  rpn_command("rpn-add");
  if (tape().lines.size() < 2) {
    why = "RPN 3 ENTER 4 + did not log two tape lines";
    return false;
  }
  undo_rpn();
  pump();
  if (rpn_.format_value(rpn_.y()) != "3" || rpn_.format_value(rpn_.x()) != "4") {
    why = "RPN undo did not restore Y=3 X=4, Y=" + rpn_.format_value(rpn_.y()) +
          " X=" + rpn_.format_value(rpn_.x());
    return false;
  }
  if (tape().lines.size() != 1 || tape().lines[0].input.find("ENTER") == std::string::npos) {
    why = "RPN undo left the 4 + tape line in place";
    return false;
  }
  redo_rpn();
  pump();
  if (tape().lines.size() < 2 || rpn_.format_value(rpn_.x()) != "7") {
    why = "RPN redo did not restore the 4 + line and X=7";
    return false;
  }

  rpn_command("rpn-1");
  rpn_command("rpn-enter");
  rpn_command("rpn-0");
  rpn_command("rpn-div");
  if (!rpn_.has_error()) {
    why = "1 ENTER 0 / did not raise a stack error";
    return false;
  }
  Gtk::Clipboard::get()->set_text("keep-me");
  copy_result_or_selection();
  if (Gtk::Clipboard::get()->wait_for_text() != "keep-me") {
    why = "RPN Copy Result overwrote the clipboard after a stack error";
    return false;
  }

  set_face(2);
  set_prog_width(64);
  set_prog_base(10);
  entry_.set_text("1+");
  refresh_preview();
  toggle_bit(0);
  if (entry_.get_text() != "1+") {
    why = "bit click wiped an incomplete entry, entry is " + entry_.get_text();
    return false;
  }

  // Round 4: multi-tab draft isolation, visible switch, RPN stacks, tab labels.
  set_face(0);
  while (docs_.size() > 1) close_tape_tab();
  tape().clear();
  doc().undo.clear();
  reset_draft();
  entry_.set_text("2+2");
  commit_entry();
  wait_ok(1);
  entry_.set_text("3+3");
  commit_entry();
  wait_ok(2);
  begin_edit(0);
  entry_.set_text("7+7");
  new_tape_tab();
  pump();
  if (editing_ >= 0 || !entry_.get_text().empty()) {
    why = "New Tape kept the previous tape's edit or entry";
    return false;
  }
  notebook_.set_current_page(0);
  pump();
  wait_ok(2);
  if (tape().lines.size() < 2 || tape().lines[0].input != "2+2") {
    why = "cancelling a mid-edit New Tape did not restore the original line";
    return false;
  }
  notebook_.set_current_page(1);
  pump();
  close_tape_tab();
  pump();

  tape().clear();
  reset_draft();
  entry_.set_text("4+4");
  commit_entry();
  wait_ok(1);
  entry_.set_text("5+5");
  commit_entry();
  wait_ok(2);
  begin_edit(1);
  entry_.set_text("1+0");
  new_tape_tab();
  pump();
  entry_.set_text("6+6");
  commit_entry();
  wait_ok(1);
  begin_edit(0);
  entry_.set_text("0+0");
  close_tape_tab();
  pump();
  wait_ok(2);
  if (editing_ >= 0 || !entry_.get_text().empty()) {
    why = "closing a tape mid-edit left the surviving tape in edit mode";
    return false;
  }
  if (tape().lines.size() != 2 || tape().lines[0].input != "4+4" || tape().lines[1].input != "5+5") {
    why = "closing a tape mid-edit changed the surviving tape";
    return false;
  }
  // A leaked edit would still be sitting in the entry; Enter must not rewrite
  // line 2 of the surviving tape.
  if (!entry_.get_text().empty()) {
    why = "closing a tape mid-edit left entry text " + entry_.get_text();
    return false;
  }
  entry_.set_text("0+0");
  commit_entry();
  wait_ok(3);
  if (tape().lines.size() != 3 || tape().lines[0].input != "4+4" || tape().lines[1].input != "5+5" ||
      tape().lines[1].result.format(false, 20) != "10" || tape().lines[2].input != "0+0") {
    why = "Enter after closing a tape mid-edit overwrote the surviving tape";
    return false;
  }
  if (lcd_.result_text() != "0") {
    why = "LCD after closing a tape is " + lcd_.result_text() + ", expected 0";
    return false;
  }

  tape().clear();
  reset_draft();
  entry_.set_text("11+11");
  commit_entry();
  wait_ok(1);
  entry_.set_text("draft-from-tape-a");
  refresh_preview();
  new_tape_tab();
  pump();
  if (!entry_.get_text().empty()) {
    why = "uncommitted entry leaked onto a new tape: " + entry_.get_text();
    return false;
  }
  insert_text("1");
  if (entry_.get_text() != "1") {
    why = "typing on a new tape appended to leaked text, entry is " + entry_.get_text();
    return false;
  }
  entry_.set_text("12+12");
  commit_entry();
  wait_ok(1);
  switch_doc(0);
  pump();
  wait_ok(1);
  if (!entry_.get_text().empty()) {
    why = "switching tapes left an uncommitted entry";
    return false;
  }
  if (!tape_view_.get_mapped() || tape_view_.get_parent() != notebook_.get_nth_page(0)) {
    why = "File → Tapes switch left the paper tape on a hidden page";
    return false;
  }
  if (tape().lines.empty() || tape().lines.back().input != "11+11") {
    why = "File → Tapes switch did not show the destination tape";
    return false;
  }
  if (lcd_.result_text() != "22") {
    why = "LCD after File → Tapes switch is " + lcd_.result_text() + ", expected 22";
    return false;
  }
  switch_doc(1);
  pump();
  wait_ok(1);
  if (!tape_view_.get_mapped() || tape_view_.get_parent() != notebook_.get_nth_page(1)) {
    why = "switching back left the paper tape on a hidden page";
    return false;
  }
  if (tape().lines.empty() || tape().lines.back().result.format(false, 20) != "24") {
    why = "second tape lost 12+12 after switching";
    return false;
  }

  set_tape_tab_title("Renamed");
  docs_[static_cast<std::size_t>(active_doc_)].title = "Renamed";
  set_tape_tab_title(docs_[static_cast<std::size_t>(active_doc_)].title);

  set_face(3);
  rpn_ = RpnEngine{};
  apply_rpn_settings();
  rpn_command("rpn-8");
  rpn_command("rpn-enter");
  rpn_command("rpn-9");
  if (rpn_.format_value(rpn_.y()) != "8" || rpn_.format_value(rpn_.x()) != "9") {
    why = "RPN tape 2 did not hold 8 ENTER 9";
    return false;
  }
  switch_doc(0);
  pump();
  if (rpn_.format_value(rpn_.x()) != "0" && rpn_.depth() > 0 && rpn_.format_value(rpn_.x()) == "9") {
    why = "RPN stack leaked from tape 2 onto tape 1, X=" + rpn_.format_value(rpn_.x());
    return false;
  }
  rpn_command("rpn-2");
  rpn_command("rpn-enter");
  rpn_command("rpn-3");
  switch_doc(1);
  pump();
  if (rpn_.format_value(rpn_.y()) != "8" || rpn_.format_value(rpn_.x()) != "9") {
    why = "RPN stack for tape 2 was not restored, Y=" + rpn_.format_value(rpn_.y()) +
          " X=" + rpn_.format_value(rpn_.x());
    return false;
  }
  rpn_command("rpn-clst");
  if (rpn_.format_value(rpn_.x()) != "0") {
    why = "CLST on tape 2 did not clear X";
    return false;
  }
  switch_doc(0);
  pump();
  if (rpn_.format_value(rpn_.y()) != "2" || rpn_.format_value(rpn_.x()) != "3") {
    why = "CLST on tape 2 cleared tape 1, Y=" + rpn_.format_value(rpn_.y()) +
          " X=" + rpn_.format_value(rpn_.x());
    return false;
  }
  undo_rpn();
  pump();
  switch_doc(1);
  pump();
  if (rpn_.format_value(rpn_.x()) != "0") {
    why = "tape 2 RPN stack changed after undoing tape 1";
    return false;
  }
  set_rpn_unlimited(true);
  rpn_command("rpn-4");
  rpn_command("rpn-enter");
  rpn_command("rpn-5");
  rpn_command("rpn-enter");
  rpn_command("rpn-6");
  switch_doc(0);
  pump();
  set_rpn_unlimited(false);
  switch_doc(1);
  pump();
  set_rpn_unlimited(true);
  if (rpn_.format_value(rpn_.x()) != "6") {
    why = "unlimited RPN stack for tape 2 was not restored, X=" + rpn_.format_value(rpn_.x());
    return false;
  }
  set_rpn_unlimited(false);
  close_tape_tab();
  pump();
  // Tape 1's last RPN undo stepped back from the typed 3, so X is 2 again.
  if (rpn_.format_value(rpn_.y()) != "2" || rpn_.format_value(rpn_.x()) != "2") {
    why = "closing tape 2 did not restore tape 1 RPN stack, Y=" + rpn_.format_value(rpn_.y()) +
          " X=" + rpn_.format_value(rpn_.x());
    return false;
  }

  set_face(0);
  while (docs_.size() > 1) close_tape_tab();
  tape().clear();
  reset_draft();
  g_log_remove_handler("Gtk", gtk_handler);
  if (tab_label_criticals != 0) {
    why = "gtk_notebook_set_tab_label CRITICAL warnings: " + std::to_string(tab_label_criticals);
    return false;
  }
  sync_min_size();
  return true;
}

void MainWindow::sync_mode_menu() {
  const bool was = updating_;
  updating_ = true;
  if (mi_basic_) mi_basic_->set_active(settings_.faceplate == 0);
  if (mi_sci_) mi_sci_->set_active(settings_.faceplate == 1);
  if (mi_prog_) mi_prog_->set_active(settings_.faceplate == 2);
  if (mi_rpn_) mi_rpn_->set_active(settings_.faceplate == 3);
  if (mi_prpn_) mi_prpn_->set_active(settings_.faceplate == 4);
  if (mi_rpn_unl_) mi_rpn_unl_->set_active(settings_.rpn_unlimited);
  if (mi_rpn_norm_) mi_rpn_norm_->set_active(settings_.rpn_format == 0);
  if (mi_rpn_fix_) mi_rpn_fix_->set_active(settings_.rpn_format == 1);
  if (mi_rpn_sci_) mi_rpn_sci_->set_active(settings_.rpn_format == 2);
  if (mi_rpn_eng_) mi_rpn_eng_->set_active(settings_.rpn_format == 3);
  if (mi_hex_) mi_hex_->set_active(settings_.prog_base == 16);
  if (mi_dec_) mi_dec_->set_active(settings_.prog_base == 10);
  if (mi_oct_) mi_oct_->set_active(settings_.prog_base == 8);
  if (mi_bin_) mi_bin_->set_active(settings_.prog_base == 2);
  if (mi_byte_) mi_byte_->set_active(settings_.word_bits == 8);
  if (mi_word_) mi_word_->set_active(settings_.word_bits == 16);
  if (mi_dword_) mi_dword_->set_active(settings_.word_bits == 32);
  if (mi_qword_) mi_qword_->set_active(settings_.word_bits == 64);
  if (mi_unsigned_) mi_unsigned_->set_active(!settings_.word_signed);
  if (mi_signed_) mi_signed_->set_active(settings_.word_signed);
  if (mi_fraction_) mi_fraction_->set_active(settings_.fraction);
  if (mi_degrees_) mi_degrees_->set_active(settings_.degrees);
  if (mi_tape_) mi_tape_->set_active(settings_.show_tape);
  if (mi_theme_classic_) mi_theme_classic_->set_active(settings_.theme == 0);
  if (mi_theme_braun_) mi_theme_braun_->set_active(settings_.theme == 1);
  if (mi_theme_amber_) mi_theme_amber_->set_active(settings_.theme == 2);
  updating_ = was;
  const bool prog = in_prog_face();
  auto reveal = [prog](Gtk::Widget* widget) {
    if (!widget) return;
    widget->set_no_show_all(!prog);
    widget->set_sensitive(prog);
    if (prog) widget->show();
    else widget->hide();
  };
  reveal(mode_base_sep_);
  reveal(mi_hex_);
  reveal(mi_dec_);
  reveal(mi_oct_);
  reveal(mi_bin_);
  reveal(mode_width_sep_);
  reveal(mi_byte_);
  reveal(mi_word_);
  reveal(mi_dword_);
  reveal(mi_qword_);
  const bool prpn = in_prog_rpn();
  auto reveal_prpn = [prpn](Gtk::Widget* widget) {
    if (!widget) return;
    widget->set_no_show_all(!prpn);
    widget->set_sensitive(prpn);
    if (prpn) widget->show();
    else widget->hide();
  };
  reveal_prpn(mode_sign_sep_);
  reveal_prpn(mi_unsigned_);
  reveal_prpn(mi_signed_);
  const bool rpn = settings_.faceplate == 3;
  const bool stack = in_stack();
  auto reveal_rpn = [rpn](Gtk::Widget* widget) {
    if (!widget) return;
    widget->set_no_show_all(!rpn);
    widget->set_sensitive(rpn);
    if (rpn) widget->show();
    else widget->hide();
  };
  auto reveal_stack = [stack](Gtk::Widget* widget) {
    if (!widget) return;
    widget->set_no_show_all(!stack);
    widget->set_sensitive(stack);
    if (stack) widget->show();
    else widget->hide();
  };
  reveal_stack(mode_rpn_sep_);
  reveal_stack(mi_rpn_unl_);
  reveal_rpn(mi_rpn_norm_);
  reveal_rpn(mi_rpn_fix_);
  reveal_rpn(mi_rpn_sci_);
  reveal_rpn(mi_rpn_eng_);
  if (mi_float_) mi_float_->set_sensitive(prog);
  if (mi_ascii_) mi_ascii_->set_sensitive(settings_.faceplate == 2);
  if (mi_fields_) mi_fields_->set_sensitive(settings_.faceplate == 2);
}

void MainWindow::apply_theme() {
  settings_.theme = clamp_theme(settings_.theme);
  set_theme(theme_from_int(settings_.theme));
  install_theme_css();
  right_.restyle();
  lcd_.restyle();
  tape_view_.restyle();
  if (basic_pad_) basic_pad_->restyle();
  if (sci_pad_) sci_pad_->restyle();
  if (prog_pad_) prog_pad_->restyle();
  if (rpn_pad_) rpn_pad_->restyle();
  if (prpn_pad_) prpn_pad_->restyle();
  if (prog_) prog_->queue_draw();
  queue_draw();
}

void MainWindow::set_theme_choice(int theme) {
  theme = clamp_theme(theme);
  if (settings_.theme == theme && current_theme() == theme_from_int(theme)) {
    sync_mode_menu();
    return;
  }
  settings_.theme = theme;
  apply_theme();
  sync_mode_menu();
  settings_.save();
}

void MainWindow::set_face(int face) {
  if (face < 0 || face > 4) face = 0;
  ensure_pad(face);
  if (programmer_face(face)) ensure_programmer();
  settings_.faceplate = face;
  sync_mode_menu();
  sync_min_size();
  fit_paned();
  const char* child = face == 0 ? "basic" : face == 1 ? "sci" : face == 2 ? "prog" : face == 3 ? "rpn" : "prpn";
  stack_.set_visible_child(child);
  lcd_.set_rpn(face == 3 || face == 4);
  if (face == 4) lcd_.set_rpn_prog("DEC", "64U");
  else lcd_.set_rpn_prog("", "");
  if (face == 3 || face == 4) {
    updating_ = true;
    entry_.set_text("");
    updating_ = false;
    entry_.hide();
    if (face == 3) refresh_rpn();
    else refresh_prpn();
  } else {
    updating_ = true;
    entry_.set_text("");
    updating_ = false;
    entry_.set_no_show_all(false);
    entry_.show();
    entry_.grab_focus();
  }
  if (face == 3 || face == 4) {
    set_can_focus(true);
    grab_focus();
  }
  update_history_menu();
  if (programmer_face(face) && prog_) {
    prog_->show_all();
    prog_->set_show_bits(settings_.show_bits);
    prog_->show();
  } else if (prog_) {
    prog_->hide();
  }
  tape_view_.refresh();
  refresh_preview();
  settings_.save();
}

void MainWindow::toggle_bit(int bit) {
  if (in_prog_rpn()) {
    note_prpn_history();
    prpn_.toggle_bit(bit);
    refresh_prpn();
    return;
  }
  const std::string typed = trim_copy(entry_.get_text().raw());
  if (!typed.empty()) {
    if (incomplete_operand(typed)) return;
    Environment env = editing_ >= 0 ? tape().environment_before(editing_) : tape().env;
    EvalOutput ev = engine_.preview(typed, env, preview_options());
    if (ev.incomplete || !ev.value.ok()) return;
  }
  WordView view = word_view(active_result(), settings_.word_bits, settings_.word_signed);
  if (!view.ok) {
    if (!typed.empty()) return;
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
  keep_entry_caret();
}

bool MainWindow::continue_from_ans() {
  if (!continue_ans_ || editing_ >= 0) return false;
  if (!trim_copy(entry_.get_text()).empty()) return false;
  if (tape().lines.empty()) return false;
  const TapeLine& line = tape().lines.back();
  return line.error.empty() && line.result.ok();
}

bool MainWindow::continue_operator_key(guint keyval) {
  const char* op = nullptr;
  if (keyval == GDK_KEY_plus || keyval == GDK_KEY_KP_Add) op = "+";
  else if (keyval == GDK_KEY_minus || keyval == GDK_KEY_KP_Subtract) op = "-";
  else if (keyval == GDK_KEY_asterisk || keyval == GDK_KEY_KP_Multiply) op = "*";
  else if (keyval == GDK_KEY_slash || keyval == GDK_KEY_KP_Divide) op = "/";
  else if (keyval == GDK_KEY_asciicircum) op = "^";
  if (!op || !continue_from_ans()) return false;
  if (basic_pad_) basic_pad_->flash_key(keyval);
  if (sci_pad_) sci_pad_->flash_key(keyval);
  if (prog_pad_) prog_pad_->flash_key(keyval);
  entry_.set_text(std::string("ans ") + op);
  entry_.set_position(static_cast<int>(entry_.get_text().size()));
  continue_ans_ = false;
  return true;
}

void MainWindow::continue_typed_ans() {
  if (!continue_ans_ || editing_ >= 0) return;
  if (tape().lines.empty()) {
    continue_ans_ = false;
    return;
  }
  const TapeLine& line = tape().lines.back();
  if (!line.error.empty() || !line.result.ok()) {
    continue_ans_ = false;
    return;
  }
  const std::string typed = entry_.get_text().raw();
  const std::string next = complete_typed_ans_operator(typed);
  if (!next.empty()) {
    updating_ = true;
    entry_.set_text(next);
    updating_ = false;
    entry_.set_position(static_cast<int>(entry_.get_text().size()));
    continue_ans_ = false;
    refresh_preview();
    return;
  }
  if (!trim_copy(typed).empty() && !ans_operator_prefix(typed)) continue_ans_ = false;
}

bool MainWindow::on_key_press_event(GdkEventKey* event) {
  if (in_prog_rpn() && handle_prpn_key(event)) return true;
  if (in_rpn() && handle_rpn_key(event)) return true;
  // Printable keys are delivered to the window, and GtkEntry's input method
  // can swallow the entry key-press. Catch operator continuation here so a
  // keyboard + after equals matches the on-screen key.
  if (event && entry_.has_focus() && continue_operator_key(event->keyval)) return true;
  return Gtk::Window::on_key_press_event(event);
}

void MainWindow::sync_min_size() {
  const int min_h = (in_prog_face() && settings_.show_bits) ? 560 : 480;
  const int min_w = window_min_width(settings_.faceplate, settings_.show_tape);
  set_size_request(min_w, min_h);
  if (settings_.width < min_w) settings_.width = min_w;
  if (settings_.height < min_h) settings_.height = min_h;
  int w = 0;
  int h = 0;
  get_size(w, h);
  if (get_mapped() && ((w > 0 && w < min_w) || (h > 0 && h < min_h))) {
    const int next_w = std::max(w, min_w);
    const int next_h = std::max(h, min_h);
    resize(next_w, next_h);
    if (get_window()) get_window()->resize(next_w, next_h);
  }
}

void MainWindow::keep_entry_caret() {
  if (in_stack()) {
    grab_focus();
    return;
  }
  const int pos = entry_.get_position();
  entry_.grab_focus();
  // GtkEntry selects the whole text when it receives focus. A keypad click
  // would then make the next typed key replace the entry instead of appending.
  entry_.select_region(pos, pos);
  entry_.set_position(pos);
}

void MainWindow::insert_text(const Glib::ustring& text) {
  Glib::ustring insert = text;
  const std::string raw = trim_copy(text.raw());
  const bool postfix = raw == "!" || lower_ascii(raw) == "not";
  const std::string op = continue_operator_text(text.raw());
  if (!op.empty() && continue_from_ans()) {
    insert = "ans " + op;
    continue_ans_ = false;
  } else if (continue_from_ans()) {
    const std::string done = complete_ans_operator(text.raw());
    if (!done.empty()) {
      insert = done;
      continue_ans_ = false;
    } else {
      continue_ans_ = false;
    }
  } else if (continue_ans_) {
    continue_ans_ = false;
  }
  if (postfix && trim_copy(entry_.get_text().raw()).empty() && insert == text) {
    set_status("No valid ans");
    return;
  }
  int pos = entry_.get_position();
  entry_.insert_text(insert, static_cast<int>(insert.bytes()), pos);
  entry_.set_position(pos);
  keep_entry_caret();
}

void MainWindow::apply_power_key(const std::string& suffix) {
  const std::string raw = trim_copy(entry_.get_text().raw());
  if (raw.empty()) {
    if (continue_from_ans()) {
      continue_ans_ = false;
      updating_ = true;
      entry_.set_text(std::string("ans") + suffix);
      updating_ = false;
      entry_.set_position(static_cast<int>(entry_.get_text().size()));
      keep_entry_caret();
      refresh_preview();
      return;
    }
    set_status(tape().lines.empty() || tape().lines.back().error.empty() ? "No value" : "No valid ans");
    return;
  }
  if (incomplete_operand(raw)) {
    set_status("Finish the expression first");
    return;
  }
  std::string next = raw;
  if (power_needs_wrap(raw)) next = "(" + raw + ")";
  next += suffix;
  updating_ = true;
  entry_.set_text(next);
  updating_ = false;
  entry_.set_position(static_cast<int>(entry_.get_text().size()));
  keep_entry_caret();
  refresh_preview();
}

void MainWindow::on_action(const Glib::ustring& action) {
  if (in_prog_rpn()) {
    prpn_command(action.raw());
    return;
  }
  if (in_rpn()) {
    rpn_command(action.raw());
    return;
  }
  if (action == "equals") {
    commit_entry();
  } else if (action == "clear") {
    if (editing_ >= 0) cancel_edit();
    entry_.set_text("");
    continue_ans_ = false;
    keep_entry_caret();
  } else if (action == "backspace") {
    const int pos = entry_.get_position();
    if (pos > 0) entry_.delete_text(pos - 1, pos);
    keep_entry_caret();
  } else if (action == "square") {
    apply_power_key("^2");
  } else if (action == "reciprocal") {
    apply_power_key("^(-1)");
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
    keep_entry_caret();
  } else if (action == "mem-store") {
    if (!preview_.ok()) {
      set_status("Nothing to store");
      return;
    }
    doc().memory = preview_;
    doc().memory_set = true;
    refresh_status();
    set_status("Stored in memory");
  } else if (action == "mem-add") {
    if (!preview_.ok()) return;
    if (!doc().memory_set) doc().memory = Value::rational(0);
    doc().memory = add_values(doc().memory, preview_, current_options());
    doc().memory_set = true;
    refresh_status();
  } else if (action == "mem-clear") {
    doc().memory = Value::rational(0);
    doc().memory_set = false;
    refresh_status();
  } else if (action == "mem-recall") {
    if (!doc().memory_set) {
      set_status("Memory is empty");
      return;
    }
    insert_text(doc().memory.edit_text(settings_.fraction, settings_.digits));
  }
}

bool MainWindow::repeat_last_operation() {
  if (editing_ >= 0 || tape().lines.empty()) return false;
  const TapeLine& last = tape().lines.back();
  if (!last.error.empty() || !last.result.ok()) return false;
  const std::string& src = last.input;
  int depth = 0;
  int at = -1;
  int oplen = 0;
  std::string op;
  for (int i = 0; i < static_cast<int>(src.size()); ++i) {
    const char c = src[static_cast<std::size_t>(i)];
    if (c == '(') ++depth;
    else if (c == ')' && depth > 0) --depth;
    if (depth != 0) continue;
    std::string found;
    int len = 0;
    if (c == '<' && i + 1 < static_cast<int>(src.size()) && src[static_cast<std::size_t>(i + 1)] == '<') {
      found = "<<";
      len = 2;
    } else if (c == '>' && i + 1 < static_cast<int>(src.size()) && src[static_cast<std::size_t>(i + 1)] == '>') {
      found = ">>";
      len = 2;
    } else if (c == '+' || c == '-' || c == '*' || c == '/' || c == '^') {
      found = std::string(1, c);
      len = 1;
    } else if (ascii_ieq_at(src, i, "and")) {
      found = "AND";
      len = 3;
    } else if (ascii_ieq_at(src, i, "xor")) {
      found = "XOR";
      len = 3;
    } else if (ascii_ieq_at(src, i, "shl")) {
      found = "shl";
      len = 3;
    } else if (ascii_ieq_at(src, i, "shr")) {
      found = "shr";
      len = 3;
    } else if (ascii_ieq_at(src, i, "mod")) {
      found = "mod";
      len = 3;
    } else if (ascii_ieq_at(src, i, "or")) {
      found = "OR";
      len = 2;
    }
    if (found.empty()) continue;
    if (unary_minus_site(src, i)) continue;
    at = i;
    oplen = len;
    op = found;
    if (len > 1) i += len - 1;
  }
  if (at < 0) return false;
  std::string rhs = trim_copy(src.substr(static_cast<std::size_t>(at + oplen)));
  if (rhs.empty()) return false;
  std::string next = std::string("ans ") + op + " " + rhs;
  updating_ = true;
  entry_.set_text(next);
  updating_ = false;
  commit_entry();
  return true;
}

void MainWindow::commit_entry() {
  if (editing_ >= 0) {
    std::string text = entry_.get_text();
    if (settings_.faceplate == 2) text = canonicalize_input(text, settings_.prog_base);
    tape().set_line(editing_, text);
    stamp_line_mode(tape().lines[static_cast<std::size_t>(editing_)]);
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
  if (text.empty()) {
    repeat_last_operation();
    return;
  }
  if (settings_.faceplate == 2) text = canonicalize_input(text, settings_.prog_base);
  push_undo();
  tape().add_line(text);
  stamp_line_mode(tape().lines.back());
  updating_ = true;
  entry_.set_text("");
  updating_ = false;
  continue_ans_ = false;
  recalc();
  save_tape();
  tape_view_.scroll_to_bottom();
}

void MainWindow::begin_edit(int index) {
  if (in_stack()) return;
  if (index < 0 || index >= static_cast<int>(tape().lines.size())) return;
  editing_ = index;
  const TapeLine& edited = tape().lines[static_cast<std::size_t>(index)];
  edit_original_ = edited.input;
  edit_base_ = edited.input_base;
  edit_programmer_ = edited.programmer;
  edit_word_bits_ = edited.word_bits;
  edit_word_signed_ = edited.word_signed;
  edit_rpn_ = edited.rpn || edited.kind == LineKind::Rpn;
  edit_kind_ = edited.kind;
  edit_result_ = edited.result;
  edit_error_ = edited.error;
  const auto undo_before = doc().undo.size();
  push_undo();
  edit_saved_ = doc().undo.size() != undo_before;
  updating_ = true;
  entry_.set_text(sanitize_utf8(edit_original_));
  entry_.set_position(static_cast<int>(entry_.get_text().size()));
  updating_ = false;
  tape_view_.set_editing(index);
  entry_.grab_focus();
  refresh_preview();
  set_status("Editing line " + std::to_string(index + 1) + " — Enter keeps it, Esc puts it back");
}

void MainWindow::cancel_edit() {
  if (editing_ < 0) return;
  tape().set_line(editing_, edit_original_);
  TapeLine& line = tape().lines[static_cast<std::size_t>(editing_)];
  line.input_base = edit_base_;
  line.programmer = edit_programmer_;
  line.word_bits = edit_word_bits_;
  line.word_signed = edit_word_signed_;
  line.rpn = edit_rpn_;
  line.kind = edit_kind_;
  line.result = edit_result_;
  line.error = edit_error_;
  line.analyzed = edit_rpn_;
  if (edit_saved_ && !doc().undo.empty()) doc().undo.pop_back();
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

bool MainWindow::save_tape() {
  return save_all_tapes();
}

bool MainWindow::save_all_tapes() {
  save_error_.clear();
  ensure_directories();
  stash_rpn();
  stash_prpn();
  bool ok = true;
  auto note_save_error = [this, &ok](const std::string& message) {
    ok = false;
    if (save_error_.empty()) save_error_ = message;
    std::cerr << "lunduke-calculator: " << message << "\n";
  };
  for (int i = 0; i < static_cast<int>(docs_.size()); ++i) {
    TapeDoc& item = docs_[static_cast<std::size_t>(i)];
    try {
      const std::string text = item.tape.serialize();
      Glib::file_set_contents(session_tape_file(i), text);
      if (!item.path.empty() && item.path != session_tape_file(i) && item.path != tape_path()) {
        write_user_tape(item.path, text, true);
      }
      if (item.have_rpn) Glib::file_set_contents(session_rpn_file(i), serialize_rpn(item.rpn));
      else remove_session_file(session_rpn_file(i));
      if (item.have_prpn) Glib::file_set_contents(session_prpn_file(i), serialize_prpn(item.prpn));
      else remove_session_file(session_prpn_file(i));
    } catch (const Glib::Error& err) {
      note_save_error(err.what());
    } catch (const std::exception& err) {
      note_save_error(err.what());
    }
  }
  try {
    Glib::KeyFile file;
    file.set_integer("session", "count", static_cast<int>(docs_.size()));
    file.set_integer("session", "active", active_doc_);
    file.set_integer("session", "faceplate", settings_.faceplate);
    for (int i = 0; i < static_cast<int>(docs_.size()); ++i) {
      const TapeDoc& item = docs_[static_cast<std::size_t>(i)];
      file.set_string("session", "title" + std::to_string(i), item.title);
      file.set_string("session", "path" + std::to_string(i), item.path);
    }
    file.save_to_file(session_manifest_path());
  } catch (const Glib::Error& err) {
    note_save_error(err.what());
  } catch (const std::exception& err) {
    note_save_error(err.what());
  }
  try {
    for (int i = static_cast<int>(docs_.size()); i < 64; ++i) {
      remove_session_file(session_tape_file(i));
      remove_session_file(session_rpn_file(i));
      remove_session_file(session_prpn_file(i));
    }
  } catch (const Glib::Error& err) {
    note_save_error(err.what());
  } catch (const std::exception& err) {
    note_save_error(err.what());
  }
  return ok;
}

void MainWindow::save_state() {
  int w = 0;
  int h = 0;
  get_size(w, h);
  if (w > 0 && h > 0) {
    settings_.width = w;
    settings_.height = h;
  }
  // A hidden tape reports a zero split. Keep the position the user set
  // while the tape was showing.
  if (settings_.show_tape && paned_.get_parent() == &root_) {
    const int tape_w = w - paned_.get_position();
    if (tape_w >= 240) remember_tape_split(settings_, tape_w);
  }
  settings_.save();
  save_all_tapes();
  if (std::getenv("LUNDUKE_CALC_SHOW") || self_test_) dump_session();
}

void MainWindow::attach_loaded_tapes() {
  for (int i = 1; i < static_cast<int>(docs_.size()); ++i) {
    auto* page = Gtk::manage(new Gtk::Box(Gtk::ORIENTATION_VERTICAL));
    tape_pages_.push_back(page);
    notebook_.append_page(*page, docs_[static_cast<std::size_t>(i)].title);
  }
}

void MainWindow::dump_session() const {
  std::cerr << "session_docs=" << docs_.size() << "\n";
  std::cerr << "session_active=" << active_doc_ << "\n";
  std::cerr << "session_face=" << settings_.faceplate << "\n";
  std::cerr << "session_word_bits=" << settings_.word_bits << "\n";
  std::cerr << "session_alloc_w=" << get_allocated_width() << "\n";
  int win_x = 0;
  int win_y = 0;
  get_position(win_x, win_y);
  std::cerr << "session_win_x=" << win_x << "\n";
  std::cerr << "session_win_y=" << win_y << "\n";
  std::cerr << "session_win_w=" << get_allocated_width() << "\n";
  std::cerr << "session_win_h=" << get_allocated_height() << "\n";
  int work_x = 0;
  int work_y = 0;
  int work_w = 0;
  int work_h = 0;
  if (const_cast<MainWindow*>(this)->monitor_workarea(work_x, work_y, work_w, work_h)) {
    std::cerr << "session_work_x=" << work_x << "\n";
    std::cerr << "session_work_y=" << work_y << "\n";
    std::cerr << "session_work_w=" << work_w << "\n";
    std::cerr << "session_work_h=" << work_h << "\n";
  }
  std::cerr << "session_status=" << status_.get_text() << "\n";
  const bool tape_mapped = settings_.show_tape && paned_.get_parent() == &root_ && notebook_.get_mapped();
  std::cerr << "session_tape_mapped=" << (tape_mapped ? "1" : "0") << "\n";
  if (tape_mapped) {
    const int tape_w = get_allocated_width() - paned_.get_position();
    std::cerr << "session_paned=" << paned_.get_position() << "\n";
    std::cerr << "session_tape_w=" << tape_w << "\n";
  }
  if (in_prog_rpn()) {
    std::cerr << "session_prpn_x=" << prpn_.tape_x() << "\n";
    std::cerr << "session_prpn_y=" << prpn_.format_value(prpn_.y()) << "\n";
    if (prpn_.has_error()) std::cerr << "session_prpn_error=" << prpn_.error_text() << "\n";
    if (prpn_.has_lastx()) std::cerr << "session_prpn_lastx=" << prpn_.format_value(prpn_.snapshot().lastx) << "\n";
  }
  for (int i = 0; i < static_cast<int>(docs_.size()); ++i) {
    const TapeDoc& item = docs_[static_cast<std::size_t>(i)];
    std::cerr << "session_title" << i << "=" << item.title << "\n";
    std::cerr << "session_lines" << i << "=" << item.tape.lines.size() << "\n";
    std::cerr << "session_path" << i << "=" << item.path << "\n";
    if (!item.tape.lines.empty()) {
      std::cerr << "session_first" << i << "=" << item.tape.lines.front().input << "\n";
      std::cerr << "session_last" << i << "=" << item.tape.lines.back().input << "\n";
    }
    int errors = 0;
    for (const TapeLine& line : item.tape.lines) {
      if (!line.error.empty()) ++errors;
    }
    std::cerr << "session_errors" << i << "=" << errors << "\n";
    if (!item.tape.lines.empty() && !item.tape.lines.back().error.empty()) {
      std::cerr << "session_lasterr" << i << "=" << item.tape.lines.back().error << "\n";
    }
    if (item.have_rpn && !item.rpn.stack.empty()) {
      std::cerr << "session_rpnx" << i << "=" << item.rpn.stack.front().format(false, 12) << "\n";
    }
    if (item.have_prpn && !item.prpn.stack.empty()) {
      std::cerr << "session_prpnx" << i << "=" << item.prpn.stack.front().format(false, 12) << "\n";
    }
  }
}

void MainWindow::reset_draft() {
  if (editing_ >= 0) cancel_edit();
  editing_ = -1;
  edit_saved_ = false;
  tape_view_.set_editing(-1);
  updating_ = true;
  entry_.set_text("");
  updating_ = false;
  preview_ = Value();
  continue_ans_ = false;
  entry_truncated_ = false;
}

void MainWindow::stash_rpn() {
  if (destroying_) return;
  if (active_doc_ < 0 || active_doc_ >= static_cast<int>(docs_.size())) return;
  TapeDoc& current = docs_[static_cast<std::size_t>(active_doc_)];
  current.rpn = rpn_.snapshot();
  current.have_rpn = true;
}

void MainWindow::load_rpn() {
  rpn_ = RpnEngine{};
  if (active_doc_ >= 0 && active_doc_ < static_cast<int>(docs_.size()) &&
      docs_[static_cast<std::size_t>(active_doc_)].have_rpn) {
    rpn_.restore(docs_[static_cast<std::size_t>(active_doc_)].rpn);
  }
  apply_rpn_settings();
  if (in_rpn()) refresh_rpn();
  if (in_prog_rpn()) refresh_prpn();
}

void MainWindow::stash_prpn() {
  if (destroying_) return;
  if (active_doc_ < 0 || active_doc_ >= static_cast<int>(docs_.size())) return;
  TapeDoc& current = docs_[static_cast<std::size_t>(active_doc_)];
  current.prpn = prpn_.snapshot();
  current.have_prpn = true;
}

void MainWindow::load_prpn() {
  prpn_ = ProgRpnEngine{};
  if (active_doc_ >= 0 && active_doc_ < static_cast<int>(docs_.size()) &&
      docs_[static_cast<std::size_t>(active_doc_)].have_prpn) {
    prpn_.restore(docs_[static_cast<std::size_t>(active_doc_)].prpn);
  }
  apply_prpn_settings();
  if (in_prog_rpn()) refresh_prpn();
}

void MainWindow::set_tape_tab_title(const std::string& title) {
  if (active_doc_ < 0 || active_doc_ >= notebook_.get_n_pages()) return;
  Gtk::Widget* page = notebook_.get_nth_page(active_doc_);
  if (!page) return;
  notebook_.set_tab_label_text(*page, title);
}

void MainWindow::show_active_tape() {
  tape_view_.bind(&tape(), &settings_);
  tape_view_.refresh();
  tape_view_.scroll_to_bottom();
  if (in_rpn()) refresh_rpn();
  else if (in_prog_rpn()) refresh_prpn();
  else {
    recalc();
    refresh_preview();
  }
  refresh_status();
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

int MainWindow::find_open_path(const std::string& path) const {
  if (path.empty()) return -1;
  for (int i = 0; i < static_cast<int>(docs_.size()); ++i) {
    if (same_tape_path(docs_[static_cast<std::size_t>(i)].path, path)) return i;
  }
  return -1;
}

bool MainWindow::open_tape_path(const std::string& path, bool cli) {
  if (path.empty()) return false;
  const int existing = find_open_path(path);
  if (existing >= 0) {
    if (existing != active_doc_) switch_doc(existing);
    remember_recent(path);
    if (!settings_.show_tape) set_show_tape(true);
    return true;
  }
  struct stat st;
  if (stat(path.c_str(), &st) == 0 && !S_ISREG(st.st_mode)) {
    const std::string message = "cannot open tape file " + path + ": not a regular file";
    if (cli) std::cerr << "lunduke-calculator: " << message << "\n";
    set_status(message);
    return false;
  }
  try {
    const std::string text = Glib::file_get_contents(path);
    const bool empty_home = docs_.size() == 1 && tape().lines.empty() && doc().path.empty();
    if (!empty_home) new_tape_tab();
    tape().deserialize(text);
    docs_[static_cast<std::size_t>(active_doc_)].path = path;
    docs_[static_cast<std::size_t>(active_doc_)].title = Glib::path_get_basename(path);
    set_tape_tab_title(docs_[static_cast<std::size_t>(active_doc_)].title);
    rebuild_tapes_menu();
    remember_recent(path);
    editing_ = -1;
    recalc();
    tape_view_.scroll_to_bottom();
    if (!settings_.show_tape) set_show_tape(true);
    save_all_tapes();
    return true;
  } catch (const Glib::Error& err) {
    if (cli) std::cerr << "lunduke-calculator: cannot open tape file " << path << "\n";
    set_status(err.what());
    return false;
  }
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
  open_tape_path(dlg.get_filename(), false);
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
    if (!write_user_tape(path, tape().serialize(), false)) {
      set_status("Cannot write " + path);
      return;
    }
    docs_[static_cast<std::size_t>(active_doc_)].path = path;
    docs_[static_cast<std::size_t>(active_doc_)].title = Glib::path_get_basename(path);
    set_tape_tab_title(docs_[static_cast<std::size_t>(active_doc_)].title);
    rebuild_tapes_menu();
    remember_recent(path);
    save_all_tapes();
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
    layout->set_text(sanitize_utf8(line.input));
    cr->move_to(40, y);
    layout->show_in_cairo_context(cr);
    const bool evaluated = line.kind == LineKind::Expr || line.kind == LineKind::Rpn;
    const bool has_result = evaluated && (!line.error.empty() || line.result.ok());
    if (has_result) {
      const std::string result = line.error.empty() ? line.result.edit_text(settings_.fraction, settings_.digits)
                                                    : line.error;
      layout->set_text(sanitize_utf8("    = " + result));
      cr->move_to(40, y + 14);
      layout->show_in_cairo_context(cr);
    }
    y += plan.row;
  }
}

void MainWindow::print_tape() {
  wait_for_eval();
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

void MainWindow::wait_for_eval() {
  bool needs_eval = false;
  for (const TapeLine& line : tape().lines) {
    if (!line.analyzed) {
      needs_eval = true;
      break;
    }
  }
  if (needs_eval && !calc_pending_) submit_calc(-1);
  const gint64 deadline = g_get_monotonic_time() + 30 * G_TIME_SPAN_SECOND;
  while ((calc_pending_ || busy_) && g_get_monotonic_time() < deadline) {
    if (Gtk::Main::events_pending()) Gtk::Main::iteration(false);
    else g_usleep(1000);
  }
  on_calc_done();
}

bool MainWindow::export_pdf(const std::string& path) {
  wait_for_eval();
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
    const Gtk::PrintOperationResult result = op->run(Gtk::PRINT_OPERATION_ACTION_EXPORT, *this);
    if (result == Gtk::PRINT_OPERATION_RESULT_ERROR) {
      std::cerr << "lunduke-calculator: cannot export PDF " << path << "\n";
      return false;
    }
  } catch (const Glib::Error& err) {
    std::cerr << err.what() << "\n";
    return false;
  }
  if (!Glib::file_test(path, Glib::FILE_TEST_EXISTS) || !Glib::file_test(path, Glib::FILE_TEST_IS_REGULAR)) {
    std::cerr << "lunduke-calculator: cannot export PDF " << path << "\n";
    return false;
  }
  return true;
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
  auto* rpn_row = Gtk::manage(new Gtk::Box(Gtk::ORIENTATION_HORIZONTAL, 8));
  rpn_row->pack_start(*Gtk::manage(new Gtk::Label("RPN FIX/SCI/ENG places")), Gtk::PACK_SHRINK);
  auto* rpn_places = Gtk::manage(new Gtk::SpinButton(1, 0));
  rpn_places->set_range(0, 16);
  rpn_places->set_increments(1, 1);
  rpn_places->set_value(settings_.rpn_places);
  rpn_row->pack_start(*rpn_places, Gtk::PACK_SHRINK);
  box->pack_start(*rpn_row, Gtk::PACK_SHRINK);
  auto* rpn_note = Gtk::manage(new Gtk::Label("Decimal places for RPN FIX, SCI, and ENG display."));
  rpn_note->set_xalign(0);
  box->pack_start(*rpn_note, Gtk::PACK_SHRINK);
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
  const int places_value = static_cast<int>(rpn_places->get_value());
  if (digits != settings_.digits || grouped != settings_.group_digits || dpi_value != settings_.dpi ||
      em_value != settings_.em_px || places_value != settings_.rpn_places) {
    settings_.digits = digits;
    settings_.group_digits = grouped;
    settings_.dpi = dpi_value;
    settings_.em_px = em_value;
    settings_.rpn_places = places_value;
    recalc();
    save_state();
    if (in_rpn()) refresh_rpn();
    if (in_prog_rpn()) refresh_prpn();
  }
}

void MainWindow::show_about() {
  Gtk::AboutDialog dlg;
  dlg.set_transient_for(*this);
  dlg.set_program_name(LC_APP_NAME);
  dlg.set_version(LC_VERSION);
  dlg.set_copyright("Copyright © 2026 Lunduke Journal");
  dlg.set_comments("An exact desktop calculator for LCOS.\n"
                   "No network, no accounts, and no telemetry.");
  dlg.set_license_type(Gtk::LICENSE_GPL_3_0);
  dlg.set_authors({"Lunduke Journal <bryan@lunduke.com>"});
  for (const std::string& path : app_icon_paths()) {
    if (!Glib::file_test(path, Glib::FILE_TEST_EXISTS)) continue;
    try {
      dlg.set_logo(Gdk::Pixbuf::create_from_file(path));
      break;
    } catch (const Glib::Error&) {
    }
  }
  dlg.run();
}

namespace {

bool same_tape_memento(const TapeMemento& a, const TapeMemento& b) {
  if (a.lines.size() != b.lines.size()) return false;
  for (std::size_t i = 0; i < a.lines.size(); ++i) {
    const TapeLine& x = a.lines[i];
    const TapeLine& y = b.lines[i];
    if (x.input != y.input || x.input_base != y.input_base || x.programmer != y.programmer ||
        x.word_bits != y.word_bits || x.word_signed != y.word_signed || x.rpn != y.rpn || x.kind != y.kind ||
        x.error != y.error) {
      return false;
    }
  }
  return true;
}

}  // namespace

TapeMemento MainWindow::capture_tape() const { return tape().capture_memento(); }

void MainWindow::update_history_menu() {
  if (in_prog_rpn()) {
    if (mi_undo_) mi_undo_->set_sensitive(!doc().prpn_undo.empty());
    if (mi_redo_) mi_redo_->set_sensitive(!doc().prpn_redo.empty());
    return;
  }
  if (in_rpn()) {
    if (mi_undo_) mi_undo_->set_sensitive(!doc().rpn_undo.empty());
    if (mi_redo_) mi_redo_->set_sensitive(!doc().rpn_redo.empty());
    return;
  }
  if (mi_undo_) mi_undo_->set_sensitive(!doc().undo.empty());
  if (mi_redo_) mi_redo_->set_sensitive(!doc().redo.empty());
}

void MainWindow::push_undo() {
  if (history_lock_) return;
  TapeMemento now = capture_tape();
  if (!doc().undo.empty() && same_tape_memento(doc().undo.back(), now)) return;
  doc().undo.push_back(std::move(now));
  if (doc().undo.size() > 100) doc().undo.erase(doc().undo.begin());
  doc().redo.clear();
  update_history_menu();
}

void MainWindow::restore_tape(const TapeMemento& m) {
  history_lock_ = true;
  editing_ = -1;
  edit_saved_ = false;
  tape_view_.set_editing(-1);
  tape().restore_memento(m);
  updating_ = true;
  entry_.set_text("");
  updating_ = false;
  preview_ = Value();
  recalc();
  save_tape();
  refresh_preview();
  sync_tools();
  history_lock_ = false;
  update_history_menu();
  set_status(doc().undo.empty() ? "Nothing to undo" : "Tape restored");
}

void MainWindow::undo_tape() {
  if (doc().undo.empty()) return;
  doc().redo.push_back(capture_tape());
  TapeMemento m = doc().undo.back();
  doc().undo.pop_back();
  restore_tape(m);
  set_status("Undone");
}

void MainWindow::redo_tape() {
  if (doc().redo.empty()) return;
  doc().undo.push_back(capture_tape());
  TapeMemento m = doc().redo.back();
  doc().redo.pop_back();
  restore_tape(m);
  set_status("Redone");
}

std::string MainWindow::copy_text_for(const Value& value) const {
  if (in_prog_face()) {
    return programmer_copy_text(value, settings_.prog_base, settings_.word_bits, settings_.word_signed);
  }
  return value.edit_text(settings_.fraction, settings_.digits);
}

void MainWindow::copy_result_or_selection() {
  if (in_prog_rpn()) {
    if (prpn_.has_error()) return;
    Gtk::Clipboard::get()->set_text(copy_text_for(prpn_.x()));
    set_status("Copied X");
    return;
  }
  if (in_rpn()) {
    if (rpn_.has_error()) return;
    Gtk::Clipboard::get()->set_text(copy_text_for(rpn_.x()));
    set_status("Copied X");
    return;
  }
  int start = 0;
  int end = 0;
  if (entry_.get_selection_bounds(start, end)) {
    entry_.copy_clipboard();
    set_status("Copied the selection");
    return;
  }
  if (preview_.ok() && !trim_copy(entry_.get_text()).empty()) {
    Gtk::Clipboard::get()->set_text(copy_text_for(preview_));
    set_status("Copied the current result");
    return;
  }
  if (editing_ < 0 && !tape().lines.empty()) {
    const TapeLine& line = tape().lines.back();
    if (line.error.empty() && line.result.ok()) {
      Gtk::Clipboard::get()->set_text(copy_text_for(line.result));
      set_status("Copied the result");
    }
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
    entry_.set_text(sanitize_utf8(line.input));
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
  reset_draft();
  stash_rpn();
  stash_prpn();
  save_all_tapes();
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
  load_rpn();
  load_prpn();
  show_active_tape();
  rebuild_tapes_menu();
  update_history_menu();
  save_all_tapes();
  if (!settings_.show_tape) set_show_tape(true);
}

void MainWindow::close_tape_tab() {
  reset_draft();
  if (docs_.size() <= 1) {
    clear_tape();
    if (!tape().lines.empty()) return;
    docs_[0].path.clear();
    docs_[0].title = "Tape";
    docs_[0].have_rpn = false;
    docs_[0].have_prpn = false;
    docs_[0].rpn = RpnSnapshot{};
    docs_[0].prpn = ProgRpnSnapshot{};
    docs_[0].memory = Value::rational(0);
    docs_[0].memory_set = false;
    rpn_ = RpnEngine{};
    apply_rpn_settings();
    prpn_ = ProgRpnEngine{};
    apply_prpn_settings();
    set_tape_tab_title("Tape");
    show_active_tape();
    save_all_tapes();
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
  load_rpn();
  load_prpn();
  show_active_tape();
  rebuild_tapes_menu();
  update_history_menu();
  save_all_tapes();
}

void MainWindow::switch_doc(int index) {
  if (destroying_) return;
  if (index < 0 || index >= static_cast<int>(docs_.size()) || index == active_doc_) return;
  ++generation_;
  worker_.cancel();
  reset_draft();
  stash_rpn();
  stash_prpn();
  save_all_tapes();
  active_doc_ = index;
  updating_ = true;
  notebook_.set_current_page(active_doc_);
  reparent_tape();
  updating_ = false;
  const std::string& title = docs_[static_cast<std::size_t>(index)].title;
  set_tape_tab_title(title);
  load_rpn();
  load_prpn();
  show_active_tape();
  update_history_menu();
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
    item->signal_activate().connect([this, path] { open_tape_path(path, false); });
    recent_menu_->append(*item);
  }
  recent_menu_->show_all();
}

void MainWindow::paste_thunk(GtkEntry* entry, gpointer data) {
  auto* self = static_cast<MainWindow*>(data);
  if (self->handle_paste()) g_signal_stop_emission_by_name(entry, "paste-clipboard");
}

void MainWindow::paste_clipboard() {
  handle_paste();
}

bool MainWindow::handle_paste() {
  Glib::ustring clip;
  try {
    clip = Gtk::Clipboard::get()->wait_for_text();
  } catch (const Glib::Error&) {
    return false;
  }
  // Fold NBSP / thin space / narrow NBSP and drop a UTF-8 BOM on every paste
  // path so a copied "42" still evaluates in Basic, Scientific, Programmer,
  // RPN, and Programmer RPN.
  std::string raw = fold_paste_padding(strip_utf8_bom(sanitize_utf8(clip.raw())));
  if (in_prog_rpn()) {
    if (raw.empty()) return false;
    const SmartPaste parsed = interpret_paste(raw);
    note_prpn_history();
    prpn_.paste_text(parsed.single ? parsed.text : raw);
    log_prpn("paste");
    refresh_prpn();
    return true;
  }
  if (in_rpn()) {
    if (raw.empty()) return false;
    const SmartPaste parsed = interpret_paste(raw);
    note_rpn_history();
    rpn_.paste_number(parsed.single ? parsed.text : raw);
    log_rpn("paste");
    refresh_rpn();
    return true;
  }
  clip = raw;
  if (clip.empty()) return false;
  while (!clip.empty() && (clip[clip.size() - 1] == '\n' || clip[clip.size() - 1] == '\r')) {
    clip.erase(clip.size() - 1);
  }
  if (clip.empty()) return true;
  const SmartPaste parsed = interpret_paste(clip.raw());
  const bool integer_base = settings_.faceplate == 2 && settings_.prog_base != 10;
  auto has_decimal = [](const std::string& text) { return text.find('.') != std::string::npos; };
  if (parsed.column && parsed.numbers.size() >= 2) {
    if (integer_base) {
      for (const std::string& number : parsed.numbers) {
        if (has_decimal(number)) {
          set_status("Currency and decimals are not valid in this base");
          return true;
        }
      }
    }
    offer_column_paste(parsed.numbers);
    return true;
  }
  std::string insert = sanitize_utf8(clip.raw());
  if (parsed.single) {
    if (integer_base && has_decimal(parsed.text)) {
      set_status("Currency and decimals are not valid in this base");
      return true;
    }
    insert = parsed.text;
  }
  int start = 0;
  int end = 0;
  if (entry_.get_selection_bounds(start, end)) entry_.delete_text(start, end);
  int pos = entry_.get_position();
  entry_.insert_text(insert, static_cast<int>(insert.size()), pos);
  entry_.set_position(pos);
  keep_entry_caret();
  refresh_preview();
  return true;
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
  Gtk::MessageDialog dlg(*this, "What's new in 1.1", false, Gtk::MESSAGE_INFO, Gtk::BUTTONS_CLOSE, true);
  dlg.set_secondary_text(
      "Calculations run in the background and Esc or Stop cancels a long one.\n"
      "Editing a line recalculates only the lines that depend on it.\n"
      "Tapes are notebooks: headings (#), comments (//), sum above, total, and average above.\n"
      "File > New Tape opens another tape. File > Tapes switches among them.\n"
      "Choose Basic, Scientific, Programmer, RPN, or Programmer RPN from the Mode menu.\n"
      "Hex, word size, and the tool windows appear in Programmer and Programmer RPN.\n"
      "RPN and Programmer RPN use ENTER to lift the stack, CLx to clear X, and undo the stack.\n"
      "View sets fractions, degrees, the paper tape, and the hardware faceplate.\n"
      "A fresh launch uses Classic Dark and hides the tape.\n"
      "The LCD keeps the last lit pixel against the right edge.\n"
      "Drag a number and every dependent line follows.\n"
      "Results line up on the decimal, negatives are carbon red, and units are muted.\n"
      "A mistake is underlined, with a suggestion you can accept with a click or Tab.\n"
      "Pasting $1,234.56 or a column of numbers is cleaned up, or offered as a sum.\n"
      "Phrases: 20% off 80, 15 is what % of 60, tip 18% on 64.20 split 3, % change from 50 to 60.\n"
      "New units cover data rates, UK fuel economy, cooking densities, and type (pt, px, em).\n"
      "Programmer and Programmer RPN add a float bit inspector. Programmer mode also has an ASCII table and named bit fields.");
  dlg.run();
}

void MainWindow::show_shortcuts() {
  Gtk::Dialog dlg("Keyboard Shortcuts", *this, true);
  dlg.add_button("_Close", Gtk::RESPONSE_CLOSE);
  int parent_w = 0;
  int parent_h = 0;
  get_size(parent_w, parent_h);
  if (parent_w < 200) parent_w = settings_.width > 0 ? settings_.width : 480;
  if (parent_h < 200) parent_h = settings_.height > 0 ? settings_.height : 600;
  const int dlg_w = std::min(500, std::max(360, parent_w - 32));
  const int dlg_h = std::min(520, std::max(320, parent_h - 56));
  dlg.set_default_size(dlg_w, dlg_h);
  auto* scroll = Gtk::manage(new Gtk::ScrolledWindow());
  scroll->set_policy(Gtk::POLICY_NEVER, Gtk::POLICY_AUTOMATIC);
  scroll->set_min_content_width(std::min(340, dlg_w - 24));
  scroll->set_min_content_height(180);
  scroll->set_max_content_height(std::max(180, dlg_h - 96));
  auto* grid = Gtk::manage(new Gtk::Grid());
  grid->set_row_spacing(2);
  grid->set_column_spacing(16);
  grid->set_margin_start(12);
  grid->set_margin_end(12);
  grid->set_margin_top(10);
  grid->set_margin_bottom(10);
  const char* rows[][2] = {
      {"Ctrl+N", "New tape"},
      {"Ctrl+O", "Open a tape"},
      {"Ctrl+S", "Save the tape"},
      {"Ctrl+W", "Close the current tape"},
      {"Ctrl+P", "Print the tape"},
      {"Ctrl+Q", "Quit"},
      {"Ctrl+C", "Copy the result or the selection"},
      {"Ctrl+V", "Paste"},
      {"Ctrl+Z", "Undo"},
      {"Ctrl+Shift+Z", "Redo"},
      {"Ctrl+Y", "Redo"},
      {"Ctrl+T", "Show or hide the paper tape"},
      {"Ctrl+1", "Basic"},
      {"Ctrl+2", "Scientific"},
      {"Ctrl+3", "Programmer"},
      {"Ctrl+4", "RPN"},
      {"Ctrl+5", "Programmer RPN"},
      {"Enter", "RPN / Programmer RPN: ENTER (lift the stack)"},
      {"Esc", "RPN / Programmer RPN: CLx"},
      {"%", "RPN: percent of Y"},
      {"e / E", "RPN: EEX (enter exponent)"},
      {"n / N / _", "RPN / Programmer RPN: CHS (change sign)"},
      {"s / S", "RPN / Programmer RPN: x↔y"},
      {"Ctrl+Z", "RPN / Programmer RPN: undo the stack"},
      {"Ctrl+Shift+Z / Ctrl+Y", "RPN / Programmer RPN: redo the stack"},
      {"F5", "Hexadecimal input"},
      {"F6", "Decimal input"},
      {"F7", "Octal input"},
      {"F8", "Binary input"},
      {"F9", "BYTE"},
      {"F10", "WORD"},
      {"F11", "DWORD"},
      {"F12", "QWORD"},
      {"Ctrl+Shift+F", "Float Inspector"},
      {"Ctrl+Shift+A", "Character Table"},
      {"Ctrl+Shift+E", "Bitfield Editor"},
      {"Enter", "Write the entry onto the tape"},
      {"Esc", "Stop a long calculation, cancel an edit, or clear the entry"},
      {"Tab", "Accept a suggestion while editing a line"},
      {"Up / Down", "Edit the previous or next tape line"},
      {"F2", "Edit the first tape line"},
      {"Ctrl+Home", "Edit the first tape line"},
      {"F1", "About"},
      {nullptr, nullptr},
  };
  for (int i = 0; rows[i][0]; ++i) {
    auto* key = Gtk::manage(new Gtk::Label(rows[i][0]));
    key->set_xalign(0);
    auto* action = Gtk::manage(new Gtk::Label(rows[i][1]));
    action->set_xalign(0);
    action->set_line_wrap(true);
    grid->attach(*key, 0, i, 1, 1);
    grid->attach(*action, 1, i, 1, 1);
  }
  scroll->add(*grid);
  dlg.get_content_area()->pack_start(*scroll, Gtk::PACK_EXPAND_WIDGET);
  dlg.show_all();
  if (auto adj = scroll->get_vadjustment()) adj->set_value(0);
  dlg.run();
}

}  // namespace lc

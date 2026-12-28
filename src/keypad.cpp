// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 LCOS <lcos@lunduke.com>

#include "keypad.hpp"

#include "theme.hpp"

#include <gdk/gdkkeysyms.h>
#include <glibmm/main.h>

namespace lc {

Keypad::~Keypad() {
  for (sigc::connection& conn : flash_conns_) conn.disconnect();
  flash_conns_.clear();
}

void Keypad::arm_flash(Gtk::Button* button) {
  button->set_state_flags(Gtk::STATE_FLAG_ACTIVE);
  // The timeout is owned by this keypad and disconnected in the destructor,
  // so it cannot run against a button that has already been destroyed.
  flash_conns_.push_back(Glib::signal_timeout().connect(
      [button] {
        if (button->get_parent()) {
          button->unset_state_flags(Gtk::STATE_FLAG_ACTIVE);
        }
        return false;
      },
      75));
}

Keypad::Keypad(Face face) : face_(face) {
  const int gap = (face == Face::Programmer || face == Face::Rpn || face == Face::ProgrammerRpn) ? 2 : 4;
  set_row_spacing(gap);
  set_column_spacing(gap);
  set_column_homogeneous(true);
  set_row_homogeneous(true);
  set_margin_start(6);
  set_margin_end(6);
  set_margin_top(face == Face::Programmer || face == Face::ProgrammerRpn ? 2 : 4);
  set_margin_bottom(face == Face::Programmer || face == Face::ProgrammerRpn ? 2 : 6);
  const char* css = face == Face::Basic ? "key key-basic" : "key key-sci";
  auto key = [&](const char* label, const char* insert, const char* action, guint kv, int c, int r,
                 int span = 1) {
    auto* button = Gtk::manage(new Gtk::Button(label));
    button->get_style_context()->add_class("key");
    if (face == Face::Basic) button->get_style_context()->add_class("key-basic");
    else if (face == Face::Programmer) button->get_style_context()->add_class("key-prog");
    else if (face == Face::ProgrammerRpn) button->get_style_context()->add_class("key-prpn");
    else if (face == Face::Rpn) button->get_style_context()->add_class("key-sci");
    else button->get_style_context()->add_class("key-sci");
    button->set_relief(Gtk::RELIEF_NONE);
    if (Gtk::Widget* child = button->get_child()) child->set_no_show_all(true);
    if (Gtk::Widget* child = button->get_child()) child->hide();
    button->set_hexpand(true);
    button->set_vexpand(true);
    button->set_can_focus(false);
    const KeyRole role = role_for_label(label);
    button->signal_draw().connect(
        [button, role](const Cairo::RefPtr<Cairo::Context>& cr) {
          paint_keycap(*button, cr, role);
          return true;
        },
        false);
    button->signal_state_flags_changed().connect([button](Gtk::StateFlags) { button->queue_draw(); });
    button->signal_clicked().connect([this, button, insert, action] {
      arm_flash(button);
      if (action && action[0]) signal_action.emit(action);
      else if (insert) signal_insert.emit(insert);
    });
    attach(*button, c, r, span, 1);
    if (kv != 0) keys_[kv] = button;
    if (label && label[0] >= '0' && label[0] <= '9' && label[1] == '\0') digit_keys_.push_back(button);
    if (label && ((label[0] >= 'A' && label[0] <= 'F') || (label[0] >= 'a' && label[0] <= 'f')) &&
        label[1] == '\0') {
      digit_keys_.push_back(button);
    }
    (void)css;
    return button;
  };

  if (face == Face::Basic) {
    key("(", "(", "", GDK_KEY_parenleft, 0, 0);
    key(")", ")", "", GDK_KEY_parenright, 1, 0);
    key("%", "%", "", GDK_KEY_percent, 2, 0);
    key("CE", "", "clear", GDK_KEY_Escape, 3, 0);
    key("BS", "", "backspace", GDK_KEY_BackSpace, 4, 0);
    key("7", "7", "", GDK_KEY_7, 0, 1);
    key("8", "8", "", GDK_KEY_8, 1, 1);
    key("9", "9", "", GDK_KEY_9, 2, 1);
    key("÷", "/", "", GDK_KEY_slash, 3, 1);
    key("^", "^", "", GDK_KEY_asciicircum, 4, 1);
    key("4", "4", "", GDK_KEY_4, 0, 2);
    key("5", "5", "", GDK_KEY_5, 1, 2);
    key("6", "6", "", GDK_KEY_6, 2, 2);
    key("×", "*", "", GDK_KEY_asterisk, 3, 2);
    key("ans", "ans", "", 0, 4, 2);
    key("1", "1", "", GDK_KEY_1, 0, 3);
    key("2", "2", "", GDK_KEY_2, 1, 3);
    key("3", "3", "", GDK_KEY_3, 2, 3);
    key("−", "-", "", GDK_KEY_minus, 3, 3);
    key("±", "", "negate", 0, 4, 3);
    key("0", "0", "", GDK_KEY_0, 0, 4);
    key(".", ".", "", GDK_KEY_period, 1, 4);
    key("+", "+", "", GDK_KEY_plus, 2, 4);
    auto* eq = key("=", "", "equals", GDK_KEY_Return, 3, 4, 2);
    keys_[GDK_KEY_KP_Enter] = eq;
    keys_[GDK_KEY_equal] = eq;
    keys_[GDK_KEY_KP_0] = keys_[GDK_KEY_0];
    keys_[GDK_KEY_KP_1] = keys_[GDK_KEY_1];
    keys_[GDK_KEY_KP_2] = keys_[GDK_KEY_2];
    keys_[GDK_KEY_KP_3] = keys_[GDK_KEY_3];
    keys_[GDK_KEY_KP_4] = keys_[GDK_KEY_4];
    keys_[GDK_KEY_KP_5] = keys_[GDK_KEY_5];
    keys_[GDK_KEY_KP_6] = keys_[GDK_KEY_6];
    keys_[GDK_KEY_KP_7] = keys_[GDK_KEY_7];
    keys_[GDK_KEY_KP_8] = keys_[GDK_KEY_8];
    keys_[GDK_KEY_KP_9] = keys_[GDK_KEY_9];
    keys_[GDK_KEY_KP_Add] = keys_[GDK_KEY_plus];
    keys_[GDK_KEY_KP_Subtract] = keys_[GDK_KEY_minus];
    keys_[GDK_KEY_KP_Multiply] = keys_[GDK_KEY_asterisk];
    keys_[GDK_KEY_KP_Divide] = keys_[GDK_KEY_slash];
    keys_[GDK_KEY_KP_Decimal] = keys_[GDK_KEY_period];
  } else if (face == Face::Scientific) {
    key("sin", "sin(", "", 0, 0, 0);
    key("cos", "cos(", "", 0, 1, 0);
    key("tan", "tan(", "", 0, 2, 0);
    key("log", "log(", "", 0, 3, 0);
    key("ln", "ln(", "", 0, 4, 0);
    key("(", "(", "", GDK_KEY_parenleft, 5, 0);
    key("asin", "asin(", "", 0, 0, 1);
    key("acos", "acos(", "", 0, 1, 1);
    key("atan", "atan(", "", 0, 2, 1);
    key("√", "sqrt(", "", 0, 3, 1);
    key("^", "^", "", GDK_KEY_asciicircum, 4, 1);
    key(")", ")", "", GDK_KEY_parenright, 5, 1);
    key("π", "pi", "", 0, 0, 2);
    key("e", "e", "", 0, 1, 2);
    key("n!", "!", "", 0, 2, 2);
    key("x²", "", "square", 0, 3, 2);
    key("1/x", "", "reciprocal", 0, 4, 2);
    key("±", "", "negate", 0, 5, 2);
    key("7", "7", "", GDK_KEY_7, 0, 3);
    key("8", "8", "", GDK_KEY_8, 1, 3);
    key("9", "9", "", GDK_KEY_9, 2, 3);
    key("÷", "/", "", GDK_KEY_slash, 3, 3);
    key("BS", "", "backspace", GDK_KEY_BackSpace, 4, 3);
    key("CE", "", "clear", GDK_KEY_Escape, 5, 3);
    key("4", "4", "", GDK_KEY_4, 0, 4);
    key("5", "5", "", GDK_KEY_5, 1, 4);
    key("6", "6", "", GDK_KEY_6, 2, 4);
    key("×", "*", "", GDK_KEY_asterisk, 3, 4);
    key("MS", "", "mem-store", 0, 4, 4);
    key("M+", "", "mem-add", 0, 5, 4);
    key("1", "1", "", GDK_KEY_1, 0, 5);
    key("2", "2", "", GDK_KEY_2, 1, 5);
    key("3", "3", "", GDK_KEY_3, 2, 5);
    key("−", "-", "", GDK_KEY_minus, 3, 5);
    key("MR", "", "mem-recall", 0, 4, 5);
    key("MC", "", "mem-clear", 0, 5, 5);
    key("0", "0", "", GDK_KEY_0, 0, 6);
    key(".", ".", "", GDK_KEY_period, 1, 6);
    key("%", "%", "", GDK_KEY_percent, 2, 6);
    key("+", "+", "", GDK_KEY_plus, 3, 6);
    key("ans", "ans", "", 0, 4, 6);
    key("=", "", "equals", GDK_KEY_Return, 5, 6);
  } else if (face == Face::ProgrammerRpn) {
    key("A", "", "prpn-A", GDK_KEY_a, 0, 0);
    key("B", "", "prpn-B", GDK_KEY_b, 1, 0);
    key("C", "", "prpn-C", GDK_KEY_c, 2, 0);
    key("D", "", "prpn-D", GDK_KEY_d, 3, 0);
    key("E", "", "prpn-E", GDK_KEY_e, 4, 0);
    key("F", "", "prpn-F", GDK_KEY_f, 5, 0);
    key("AND", "", "prpn-and", GDK_KEY_ampersand, 0, 1);
    key("OR", "", "prpn-or", GDK_KEY_bar, 1, 1);
    key("XOR", "", "prpn-xor", GDK_KEY_asciicircum, 2, 1);
    key("NOT", "", "prpn-not", GDK_KEY_asciitilde, 3, 1);
    key("SHL", "", "prpn-shl", 0, 4, 1);
    key("SHR", "", "prpn-shr", 0, 5, 1);
    key("ROL", "", "prpn-rol", 0, 0, 2);
    key("ROR", "", "prpn-ror", 0, 1, 2);
    key("ASR", "", "prpn-asr", 0, 2, 2);
    key("MOD", "", "prpn-mod", 0, 3, 2);
    key("CLZ", "", "prpn-clz", 0, 4, 2);
    key("POP", "", "prpn-pop", 0, 5, 2);
    key("x↔y", "", "prpn-swap", 0, 0, 3);
    key("R↓", "", "prpn-rdn", 0, 1, 3);
    key("R↑", "", "prpn-rup", 0, 2, 3);
    key("DROP", "", "prpn-drop", 0, 3, 3);
    key("CLx", "", "prpn-clx", GDK_KEY_Escape, 4, 3);
    key("CLST", "", "prpn-clst", 0, 5, 3);
    key("7", "", "prpn-7", GDK_KEY_7, 0, 4);
    key("8", "", "prpn-8", GDK_KEY_8, 1, 4);
    key("9", "", "prpn-9", GDK_KEY_9, 2, 4);
    key("÷", "", "prpn-div", GDK_KEY_slash, 3, 4);
    key("LASTx", "", "prpn-lastx", 0, 4, 4);
    key("STO", "", "prpn-sto", 0, 5, 4);
    key("4", "", "prpn-4", GDK_KEY_4, 0, 5);
    key("5", "", "prpn-5", GDK_KEY_5, 1, 5);
    key("6", "", "prpn-6", GDK_KEY_6, 2, 5);
    key("×", "", "prpn-mul", GDK_KEY_asterisk, 3, 5);
    key("RCL", "", "prpn-rcl", 0, 4, 5);
    key("FLT", "", "prpn-flt", 0, 5, 5);
    key("1", "", "prpn-1", GDK_KEY_1, 0, 6);
    key("2", "", "prpn-2", GDK_KEY_2, 1, 6);
    key("3", "", "prpn-3", GDK_KEY_3, 2, 6);
    key("−", "", "prpn-sub", GDK_KEY_minus, 3, 6);
    key("CHS", "", "prpn-chs", 0, 4, 6);
    key("BS", "", "prpn-bs", GDK_KEY_BackSpace, 5, 6);
    key("0", "", "prpn-0", GDK_KEY_0, 0, 7);
    key("BSW", "", "prpn-bswap", 0, 1, 7);
    auto* ent = key("ENTER", "", "prpn-enter", GDK_KEY_Return, 2, 7, 2);
    keys_[GDK_KEY_KP_Enter] = ent;
    key("+", "", "prpn-add", GDK_KEY_plus, 4, 7, 2);
  } else if (face == Face::Rpn) {
    key("sin", "", "rpn-sin", 0, 0, 0);
    key("cos", "", "rpn-cos", 0, 1, 0);
    key("tan", "", "rpn-tan", 0, 2, 0);
    key("√x", "", "rpn-sqrt", 0, 3, 0);
    key("x²", "", "rpn-sq", 0, 4, 0);
    key("y^x", "", "rpn-pow", GDK_KEY_asciicircum, 5, 0);
    key("asin", "", "rpn-asin", 0, 0, 1);
    key("acos", "", "rpn-acos", 0, 1, 1);
    key("atan", "", "rpn-atan", 0, 2, 1);
    key("ln", "", "rpn-ln", 0, 3, 1);
    key("log", "", "rpn-log", 0, 4, 1);
    key("10^x", "", "rpn-pow10", 0, 5, 1);
    key("π", "", "rpn-pi", 0, 0, 2);
    key("e", "", "rpn-e", 0, 1, 2);
    key("e^x", "", "rpn-exp", 0, 2, 2);
    key("x!", "", "rpn-fact", 0, 3, 2);
    key("1/x", "", "rpn-inv", 0, 4, 2);
    key("%", "", "rpn-pct", GDK_KEY_percent, 5, 2);
    key("x↔y", "", "rpn-swap", 0, 0, 3);
    key("R↓", "", "rpn-rdn", 0, 1, 3);
    key("R↑", "", "rpn-rup", 0, 2, 3);
    key("DROP", "", "rpn-drop", 0, 3, 3);
    key("CLx", "", "rpn-clx", GDK_KEY_Escape, 4, 3);
    key("CLST", "", "rpn-clst", 0, 5, 3);
    key("7", "", "rpn-7", GDK_KEY_7, 0, 4);
    key("8", "", "rpn-8", GDK_KEY_8, 1, 4);
    key("9", "", "rpn-9", GDK_KEY_9, 2, 4);
    key("÷", "", "rpn-div", GDK_KEY_slash, 3, 4);
    key("LASTx", "", "rpn-lastx", 0, 4, 4);
    key("STO", "", "rpn-sto", 0, 5, 4);
    key("4", "", "rpn-4", GDK_KEY_4, 0, 5);
    key("5", "", "rpn-5", GDK_KEY_5, 1, 5);
    key("6", "", "rpn-6", GDK_KEY_6, 2, 5);
    key("×", "", "rpn-mul", GDK_KEY_asterisk, 3, 5);
    key("RCL", "", "rpn-rcl", 0, 4, 5);
    key("EEX", "", "rpn-eex", 0, 5, 5);
    key("1", "", "rpn-1", GDK_KEY_1, 0, 6);
    key("2", "", "rpn-2", GDK_KEY_2, 1, 6);
    key("3", "", "rpn-3", GDK_KEY_3, 2, 6);
    key("−", "", "rpn-sub", GDK_KEY_minus, 3, 6);
    key("CHS", "", "rpn-chs", 0, 4, 6);
    key("BS", "", "rpn-bs", GDK_KEY_BackSpace, 5, 6);
    key("0", "", "rpn-0", GDK_KEY_0, 0, 7);
    key(".", "", "rpn-dot", GDK_KEY_period, 1, 7);
    auto* ent = key("ENTER", "", "rpn-enter", GDK_KEY_Return, 2, 7, 2);
    keys_[GDK_KEY_KP_Enter] = ent;
    key("+", "", "rpn-add", GDK_KEY_plus, 4, 7, 2);
  } else {
    key("A", "A", "", GDK_KEY_a, 0, 0);
    key("B", "B", "", GDK_KEY_b, 1, 0);
    key("C", "C", "", GDK_KEY_c, 2, 0);
    key("D", "D", "", GDK_KEY_d, 3, 0);
    key("E", "E", "", GDK_KEY_e, 4, 0);
    key("F", "F", "", GDK_KEY_f, 5, 0);
    key("AND", " AND ", "", 0, 0, 1);
    key("OR", " OR ", "", 0, 1, 1);
    key("XOR", " XOR ", "", 0, 2, 1);
    key("NOT", "NOT ", "", 0, 3, 1);
    key("<<", "<<", "", 0, 4, 1);
    key(">>", ">>", "", 0, 5, 1);
    key("7", "7", "", GDK_KEY_7, 0, 2);
    key("8", "8", "", GDK_KEY_8, 1, 2);
    key("9", "9", "", GDK_KEY_9, 2, 2);
    key("÷", "/", "", GDK_KEY_slash, 3, 2);
    key("BS", "", "backspace", GDK_KEY_BackSpace, 4, 2);
    key("CE", "", "clear", GDK_KEY_Escape, 5, 2);
    key("4", "4", "", GDK_KEY_4, 0, 3);
    key("5", "5", "", GDK_KEY_5, 1, 3);
    key("6", "6", "", GDK_KEY_6, 2, 3);
    key("×", "*", "", GDK_KEY_asterisk, 3, 3);
    key("(", "(", "", GDK_KEY_parenleft, 4, 3);
    key(")", ")", "", GDK_KEY_parenright, 5, 3);
    key("1", "1", "", GDK_KEY_1, 0, 4);
    key("2", "2", "", GDK_KEY_2, 1, 4);
    key("3", "3", "", GDK_KEY_3, 2, 4);
    key("−", "-", "", GDK_KEY_minus, 3, 4);
    key("±", "", "negate", 0, 4, 4);
    key("MOD", " mod ", "", 0, 5, 4);
    key("0", "0", "", GDK_KEY_0, 0, 5);
    key(".", ".", "", GDK_KEY_period, 1, 5);
    key("+", "+", "", GDK_KEY_plus, 2, 5);
    key("=", "", "equals", GDK_KEY_Return, 3, 5, 3);
  }
  auto alias = [this](guint from, guint to) {
    const auto it = keys_.find(to);
    if (it != keys_.end()) keys_[from] = it->second;
  };
  alias(GDK_KEY_KP_0, GDK_KEY_0);
  alias(GDK_KEY_KP_1, GDK_KEY_1);
  alias(GDK_KEY_KP_2, GDK_KEY_2);
  alias(GDK_KEY_KP_3, GDK_KEY_3);
  alias(GDK_KEY_KP_4, GDK_KEY_4);
  alias(GDK_KEY_KP_5, GDK_KEY_5);
  alias(GDK_KEY_KP_6, GDK_KEY_6);
  alias(GDK_KEY_KP_7, GDK_KEY_7);
  alias(GDK_KEY_KP_8, GDK_KEY_8);
  alias(GDK_KEY_KP_9, GDK_KEY_9);
  alias(GDK_KEY_KP_Add, GDK_KEY_plus);
  alias(GDK_KEY_KP_Subtract, GDK_KEY_minus);
  alias(GDK_KEY_KP_Multiply, GDK_KEY_asterisk);
  alias(GDK_KEY_KP_Divide, GDK_KEY_slash);
  alias(GDK_KEY_KP_Decimal, GDK_KEY_period);
  alias(GDK_KEY_KP_Enter, GDK_KEY_Return);
  alias(GDK_KEY_equal, GDK_KEY_Return);
}

void Keypad::flash_key(guint keyval) {
  if (keyval >= GDK_KEY_A && keyval <= GDK_KEY_F) {
    keyval = keyval - GDK_KEY_A + GDK_KEY_a;
  }
  const auto it = keys_.find(keyval);
  if (it != keys_.end() && it->second) {
    arm_flash(it->second);
  }
}

void Keypad::restyle() {
  queue_draw();
  for (Gtk::Widget* child : get_children()) {
    child->queue_draw();
  }
}

void Keypad::set_input_base(int base) {
  if (face_ != Face::Programmer && face_ != Face::ProgrammerRpn) return;
  for (Gtk::Button* button : digit_keys_) {
    const Glib::ustring label = button->get_label();
    if (label.empty()) continue;
    const gunichar ch = label[0];
    bool ok = true;
    if (ch >= '0' && ch <= '9') {
      const int d = static_cast<int>(ch - '0');
      ok = d < base;
    } else if (ch >= 'A' && ch <= 'F') {
      ok = base == 16;
    }
    button->set_sensitive(ok);
  }
}

}  // namespace lc

// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 LCOS <lcos@lunduke.com>

#include "rpn.hpp"
#include "tape.hpp"

#include <iostream>
#include <string>

namespace {

int g_failed = 0;
int g_passed = 0;

void expect(bool cond, const std::string& msg) {
  if (!cond) {
    std::cerr << "FAIL " << msg << "\n";
    ++g_failed;
  } else {
    ++g_passed;
  }
}

void expect_eq(const std::string& got, const std::string& want, const std::string& msg) {
  if (got != want) {
    std::cerr << "FAIL " << msg << "\n  got  [" << got << "]\n  want [" << want << "]\n";
    ++g_failed;
  } else {
    ++g_passed;
  }
}

void type_num(lc::RpnEngine& r, const std::string& n) {
  for (char c : n) {
    if (c == '.') r.decimal();
    else if (c == '-') r.chs();
    else r.digit(c);
  }
}

std::string x_of(lc::RpnEngine& r) { return r.format_value(r.x()); }

}  // namespace

int main() {
  {
    lc::RpnEngine r;
    type_num(r, "5");
    r.enter();
    r.binary('*');
    expect_eq(x_of(r), "25", "5 ENTER × = 25");
  }
  {
    lc::RpnEngine r;
    type_num(r, "3");
    r.enter();
    type_num(r, "4");
    r.binary('+');
    expect_eq(x_of(r), "7", "3 ENTER 4 + = 7");
  }
  {
    lc::RpnEngine r;
    type_num(r, "1");
    r.enter();
    type_num(r, "2");
    r.enter();
    type_num(r, "3");
    r.enter();
    type_num(r, "4");
    expect_eq(r.format_value(r.y()), "3", "classic Y after filling");
    auto rows = r.display_rows();
    expect_eq(rows[0], "1", "classic T");
    expect_eq(rows[1], "2", "classic Z");
    expect_eq(rows[2], "3", "classic Y display");
    expect_eq(rows[3], "4", "classic X display");
    r.binary('+');
    // 3+4=7, T replicates: T=1, Z=1, Y=2, X=7
    rows = r.display_rows();
    expect_eq(rows[0], "1", "T replicates into T after binary");
    expect_eq(rows[1], "1", "T replicates into Z after binary");
    expect_eq(rows[2], "2", "old Z drops to Y");
    expect_eq(rows[3], "7", "binary result in X");
  }
  {
    lc::RpnEngine r;
    r.set_stack_mode(lc::StackMode::Unlimited);
    type_num(r, "1");
    r.enter();
    type_num(r, "2");
    r.enter();
    type_num(r, "3");
    r.enter();
    type_num(r, "4");
    r.enter();
    type_num(r, "5");
    expect(r.depth() >= 5, "unlimited stack grows past 4");
    expect_eq(r.format_value(r.x()), "5", "unlimited X after five ENTERs");
    r.drop();
    expect_eq(x_of(r), "4", "DROP pops X in unlimited mode");
    r.clst();
    expect_eq(x_of(r), "0", "empty unlimited stack shows 0");
  }
  {
    lc::RpnEngine r;
    type_num(r, "8");
    r.enter();
    type_num(r, "2");
    r.swap_xy();
    expect_eq(x_of(r), "8", "x↔y puts Y in X");
    expect_eq(r.format_value(r.y()), "2", "x↔y puts X in Y");
    r.roll_down();
    r.roll_up();
    expect_eq(x_of(r), "8", "R↓ then R↑ restores X");
    r.drop();
    expect_eq(x_of(r), "2", "DROP leaves former Y");
    r.clx();
    expect_eq(x_of(r), "0", "CLx zeros X");
    expect(!r.lift_enabled(), "CLx disables stack lift");
    type_num(r, "9");
    expect_eq(x_of(r), "9", "digit after CLx overwrites X");
  }
  {
    lc::RpnEngine r;
    type_num(r, "6");
    r.enter();
    type_num(r, "7");
    r.binary('*');
    expect_eq(x_of(r), "42", "product before LASTx");
    r.recall_lastx();
    expect_eq(x_of(r), "7", "LASTx recalls pre-op X");
  }
  {
    lc::RpnEngine r;
    type_num(r, "1");
    r.decimal();
    type_num(r, "5");
    r.eex();
    r.chs();
    type_num(r, "3");
    r.enter();
    expect(r.x().ok(), "1.5e-3 parses");
    const std::string shown = r.x().format(false, 8);
    expect(shown.find("0.0015") != std::string::npos || shown.find("1.5") != std::string::npos,
           "EEX with negative exponent, got " + shown);
    r.chs();
    expect(r.x().is_rational() ? r.x().q() < 0 : r.format_value(r.x()).find('-') != std::string::npos,
           "CHS on finished X flips mantissa");
  }
  {
    lc::RpnEngine r;
    type_num(r, "12");
    r.store();
    expect(r.memory_set(), "STO sets MEM");
    r.clx();
    r.recall();
    expect_eq(x_of(r), "12", "RCL restores stored X");
  }
  {
    lc::RpnEngine r;
    type_num(r, "5");
    r.enter();
    r.drop();
    expect(r.undo(), "undo DROP");
    expect_eq(x_of(r), "5", "undo restores X after DROP");
    expect(r.redo(), "redo DROP");
    r.clx();
    expect(r.undo(), "undo CLx");
    r.binary('+');
    expect(r.undo(), "undo operator");
  }
  {
    lc::RpnEngine r;
    r.set_format(lc::DisplayFormat::Fix, 4);
    type_num(r, "1");
    r.enter();
    type_num(r, "2");
    r.binary('/');
    expect_eq(r.format_value(r.x()), "0.5000", "FIX 4 shows 0.5000");
    r.set_format(lc::DisplayFormat::Sci, 4);
    type_num(r, "1000");
    r.enter();
    const std::string sci = r.format_value(r.x());
    expect(sci.find('e') != std::string::npos || sci.find('E') != std::string::npos, "SCI uses an exponent: " + sci);
    r.set_format(lc::DisplayFormat::Eng, 2);
    lc::Value milli = lc::Value::rational(lc::q_make(47, 10000));
    expect_eq(lc::format_rpn_number(milli, lc::DisplayFormat::Eng, 2, 20, false), "4.70e-3", "ENG 4.70e-3");
    lc::Value kilo;
    {
      lc::Engine engine;
      lc::Environment env;
      kilo = engine.evaluate("12500", env, lc::Options()).value;
    }
    expect_eq(lc::format_rpn_number(kilo, lc::DisplayFormat::Eng, 1, 20, false), "12.5e3", "ENG 12.5e3");
  }
  {
    lc::Options deg;
    deg.degrees = true;
    lc::RpnEngine r;
    r.set_options(deg);
    type_num(r, "90");
    r.unary("sin");
    expect_eq(x_of(r), "1", "sin(90) in DEG is 1");
    lc::Options rad;
    rad.degrees = false;
    r.set_options(rad);
    r.clst();
    r.push_pi();
    type_num(r, "2");
    r.binary('/');
    r.unary("sin");
    const std::string s = x_of(r);
    expect(s == "1" || s.find("0.999") == 0 || s.find("1.000") == 0, "sin(pi/2) in RAD is 1, got " + s);
  }
  {
    lc::RpnEngine r;
    type_num(r, "1");
    r.enter();
    type_num(r, "0");
    r.binary('/');
    expect(r.has_error(), "divide by zero reports an error");
    expect_eq(r.format_value(r.y()), "1", "divide by zero leaves Y");
    expect_eq(x_of(r), "0", "divide by zero leaves X");
    r.clx();
    expect(!r.has_error(), "CLx clears the error");
    type_num(r, "4");
    r.unary("sqrt");
    expect_eq(x_of(r), "2", "sqrt after error recovery");
    r.unary("ln");
    // ln(2) is fine
    r.chs();
    r.unary("ln");
    expect(r.has_error(), "ln of a negative is a domain error");
    r.clx();
    expect(!r.has_error(), "CLx clears a domain error");
  }
  {
    lc::RpnEngine r;
    type_num(r, "2");
    r.backspace();
    expect(!r.entering() || r.entry().empty(), "backspace while entering deletes a digit");
    type_num(r, "8");
    r.enter();
    r.backspace();
    expect_eq(x_of(r), "0", "backspace on a finished result is CLx");
  }
  {
    lc::Tape tape;
    tape.add_rpn_line("3 ENTER 4 +", lc::Value::rational(7));
    tape.recalculate(lc::Engine{}, lc::Options{});
    expect(tape.lines.size() == 1, "RPN tape line is kept");
    expect(tape.lines[0].kind == lc::LineKind::Rpn, "RPN tape line keeps its kind");
    expect(tape.lines[0].result.ok() && tape.lines[0].result.q() == 7, "RPN tape line keeps its result");
    const std::string saved = tape.serialize();
    expect(saved.find("rpn") != std::string::npos, "saved tape records the RPN line");
    lc::Tape loaded;
    loaded.deserialize(saved);
    loaded.recalculate(lc::Engine{}, lc::Options{});
    expect(!loaded.lines.empty(), "RPN tape reloads");
  }

  if (g_failed) {
    std::cerr << g_failed << " failed, " << g_passed << " passed\n";
    return 1;
  }
  std::cout << "rpn ok " << g_passed << "\n";
  return 0;
}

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
    lc::RpnEngine r;
    r.eex();
    expect_eq(r.entry(), "1e", "idle EEX starts mantissa 1");
    r.digit('3');
    r.enter();
    expect_eq(x_of(r), "1000", "EEX 3 ENTER = 1000");
  }
  {
    lc::RpnEngine r;
    r.clx();
    r.eex();
    r.digit('3');
    r.enter();
    expect_eq(x_of(r), "1000", "EEX after CLx still starts 1e");
  }
  {
    lc::RpnEngine r;
    type_num(r, "5");
    r.enter();
    r.eex();
    expect_eq(r.entry(), "1e", "EEX after ENTER starts 1e, not 5e");
    expect_eq(r.format_value(r.y()), "5", "EEX after ENTER leaves Y");
    r.digit('3');
    expect_eq(x_of(r), "1000", "5 ENTER EEX 3 puts 1000 in X");
    expect_eq(r.format_value(r.y()), "5", "5 ENTER EEX 3 leaves Y=5");
    r.enter();
  }
  {
    lc::RpnEngine r;
    type_num(r, "3");
    r.enter();
    type_num(r, "4");
    r.binary('+');
    expect(r.lift_enabled(), "lift is enabled after a finished +");
    r.eex();
    expect_eq(r.entry(), "1e", "EEX after + starts 1e");
    expect_eq(r.format_value(r.y()), "7", "EEX after + lifts 7 into Y");
    r.digit('3');
    expect_eq(x_of(r), "1000", "EEX 3 after + is 1000");
    expect_eq(r.format_value(r.y()), "7", "Y stays 7 after EEX 3");
    r.enter();
  }
  {
    expect_eq(lc::format_rpn_number(lc::Value::rational(lc::q_make(9996, 1000)), lc::DisplayFormat::Sci, 2, 20, false),
              "1.00e1", "SCI 2 rounds 9.996 to 1.00e1");
    expect_eq(lc::format_rpn_number(lc::Value::rational(lc::q_make(9996, 1000)), lc::DisplayFormat::Eng, 2, 20, false),
              "10.00e0", "ENG 2 rounds 9.996 to 10.00e0");
    expect_eq(lc::format_rpn_number(lc::Value::rational(lc::q_make(9996, 10)), lc::DisplayFormat::Sci, 2, 20, false),
              "1.00e3", "SCI 2 rounds 999.6 to 1.00e3");
    expect_eq(lc::format_rpn_number(lc::Value::rational(lc::q_make(9996, 10)), lc::DisplayFormat::Eng, 2, 20, false),
              "999.60e0", "ENG 2 keeps 999.6 as 999.60e0");
    expect_eq(lc::format_rpn_number(lc::Value::rational(lc::q_make(999996, 1000)), lc::DisplayFormat::Eng, 2, 20, false),
              "1.00e3", "ENG 2 carry 999.996 to 1.00e3");
    expect_eq(lc::format_rpn_number(lc::Value::rational(lc::q_make(999996, 100000)), lc::DisplayFormat::Sci, 2, 20, false),
              "1.00e1", "SCI 2 rounds 9.99996 to 1.00e1");
    expect_eq(lc::format_rpn_number(lc::Value::rational(lc::q_make(-9996, 1000)), lc::DisplayFormat::Sci, 2, 20, false),
              "-1.00e1", "SCI 2 rounds -9.996");
    expect_eq(lc::format_rpn_number(lc::Value::rational(lc::q_make(-9996, 1000)), lc::DisplayFormat::Eng, 2, 20, false),
              "-10.00e0", "ENG 2 rounds -9.996");
    expect_eq(lc::format_rpn_number(lc::Value::rational(0), lc::DisplayFormat::Sci, 2, 20, false), "0.00",
              "SCI 2 of 0");
    expect_eq(lc::format_rpn_number(lc::Value::rational(0), lc::DisplayFormat::Eng, 2, 20, false), "0.00",
              "ENG 2 of 0");
  }
  {
    lc::RpnEngine r;
    type_num(r, "3");
    r.enter();
    type_num(r, "4");
    r.binary('+');
    type_num(r, "7");
    r.enter();
    type_num(r, "0");
    r.binary('/');
    expect(r.has_error(), "7 ENTER 0 / is an error");
    r.clx();
    r.recall_lastx();
    expect_eq(x_of(r), "4", "failed divide leaves LASTx from the previous good op");
  }
  {
    lc::RpnEngine r;
    type_num(r, "0");
    r.enter();
    type_num(r, "5");
    r.set_stack_mode(lc::StackMode::Unlimited);
    expect(r.depth() == 2, "0 ENTER 5 stays depth 2 in Unlimited");
    expect_eq(r.format_value(r.y()), "0", "Unlimited Y keeps the entered 0");
    expect_eq(x_of(r), "5", "Unlimited X stays 5");
  }
  {
    lc::RpnEngine r;
    type_num(r, "0");
    r.enter();
    type_num(r, "0");
    r.enter();
    type_num(r, "7");
    r.set_stack_mode(lc::StackMode::Unlimited);
    expect(r.depth() == 3, "0 ENTER 0 ENTER 7 stays depth 3");
    expect_eq(x_of(r), "7", "Unlimited X is 7");
    expect_eq(r.format_value(r.y()), "0", "Unlimited Y is the second entered 0");
    expect_eq(r.display_rows()[1], "0", "Unlimited Z is the first entered 0");
  }
  {
    lc::RpnEngine r;
    type_num(r, "12");
    r.paste_number("hello");
    expect(r.has_error(), "bad paste reports an error");
    expect(!r.entering(), "bad paste stops entry");
    const auto rows = r.display_rows();
    expect(rows[3] != "12", "paste error is visible instead of 12, got " + rows[3]);
    expect(rows[3].find("12") == std::string::npos, "X shows the paste error, got " + rows[3]);
  }
  {
    lc::RpnEngine r;
    r.paste_number(std::string("\xC2\xA0") + "42" + "\xC2\xA0");
    expect(!r.has_error(), "NBSP-padded paste is accepted");
    expect_eq(x_of(r), "42", "RPN paste NBSP-padded 42");
    r.clst();
    r.paste_number(std::string("\xEF\xBB\xBF") + "42");
    expect(!r.has_error(), "BOM paste is accepted");
    expect_eq(x_of(r), "42", "RPN paste UTF-8 BOM + 42");
  }
  {
    lc::RpnEngine r;
    type_num(r, "10");
    r.enter();
    type_num(r, "80");
    r.binary('^');
    const std::string shown = r.format_value(r.x());
    expect(shown.find('e') != std::string::npos || shown.find('E') != std::string::npos,
           "10^80 Normal display uses scientific notation, got " + shown);
    expect(shown.find("…") == std::string::npos, "huge Normal display is not ellipsized");
    expect(shown.size() <= 12, "huge Normal display stays compact, got " + shown);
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
    expect(loaded.lines[0].rpn && loaded.lines[0].kind == lc::LineKind::Rpn, "reload keeps the RPN flag");
    expect(loaded.lines[0].input.find("//") == std::string::npos, "reload strips the // rpn prefix");
    expect(loaded.lines[0].result.ok() && loaded.lines[0].result.q() == 7, "reload keeps the stored 7");
    loaded.recalculate(lc::Engine{}, lc::Options{});
    expect(!loaded.lines.empty(), "RPN tape reloads");
    expect(loaded.lines[0].kind == lc::LineKind::Rpn, "reloaded RPN line is not a grey comment");
    expect(loaded.lines[0].error.empty(), "reloaded RPN line has no error, " + loaded.lines[0].error);
    expect(loaded.lines[0].result.ok() && loaded.lines[0].result.q() == 7, "reloaded RPN line still shows 7");
  }
  {
    lc::Tape tape;
    tape.add_rpn_line("3 ENTER", lc::Value::rational(3));
    tape.add_rpn_line("4 +", lc::Value::rational(7));
    const std::string saved = tape.serialize();
    lc::Tape loaded;
    loaded.deserialize(saved);
    loaded.recalculate(lc::Engine{}, lc::Options{});
    expect(loaded.lines.size() == 2, "two RPN lines reload");
    expect(loaded.lines[0].input == "3 ENTER" && loaded.lines[0].result.ok() && loaded.lines[0].result.q() == 3,
           "ENTER line reloads with 3");
    expect(loaded.lines[1].input == "4 +" && loaded.lines[1].result.ok() && loaded.lines[1].result.q() == 7,
           "plus line reloads with 7");
    loaded.set_line(1, loaded.lines[1].input);
    expect(loaded.lines[1].rpn, "rewriting the same RPN text keeps the RPN flag");
  }
  {
    lc::RpnEngine r;
    r.set_stack_mode(lc::StackMode::Unlimited);
    r.clst();
    r.paste_number("5");
    type_num(r, "3");
    r.binary('+');
    expect_eq(x_of(r), "8", "unlimited paste 5 then 3 + is 8");
  }
  {
    lc::RpnEngine r;
    r.set_stack_mode(lc::StackMode::Unlimited);
    r.clst();
    r.push_pi();
    type_num(r, "2");
    r.binary('/');
    const std::string shown = r.x().format(false, 12);
    expect(shown.find("1.57079") == 0, "unlimited pi 2 / is pi/2, got " + shown);
  }
  {
    lc::RpnEngine r;
    r.set_stack_mode(lc::StackMode::Unlimited);
    r.clst();
    r.push_e();
    type_num(r, "1");
    r.binary('+');
    const std::string shown = r.x().format(false, 12);
    expect(shown.find("3.718") == 0, "unlimited e 1 + is e+1, got " + shown);
  }
  {
    lc::RpnEngine r;
    r.set_stack_mode(lc::StackMode::Unlimited);
    type_num(r, "12");
    r.store();
    r.clst();
    r.recall();
    type_num(r, "3");
    r.binary('+');
    expect_eq(x_of(r), "15", "unlimited RCL 12 then 3 + is 15");
  }
  {
    lc::RpnEngine r;
    r.set_stack_mode(lc::StackMode::Unlimited);
    type_num(r, "4");
    r.enter();
    type_num(r, "2");
    r.binary('+');
    r.clst();
    r.recall_lastx();
    type_num(r, "3");
    r.binary('+');
    expect_eq(x_of(r), "5", "unlimited LASTx then 3 + uses the saved X");
  }
  {
    lc::RpnEngine r;
    r.set_stack_mode(lc::StackMode::Unlimited);
    r.clst();
    r.decimal();
    type_num(r, "5");
    r.enter();
    type_num(r, "2");
    r.binary('+');
    expect_eq(x_of(r), "2.5", "unlimited .5 ENTER 2 + is 2.5");
  }
  {
    lc::RpnEngine r;
    r.set_stack_mode(lc::StackMode::Unlimited);
    r.clst();
    r.paste_number("5");
    r.chs();
    expect_eq(x_of(r), "-5", "unlimited paste 5 then idle CHS is -5");
    type_num(r, "3");
    expect_eq(r.format_value(r.y()), "-5", "digit after idle CHS lifts -5 into Y");
    r.binary('+');
    expect_eq(x_of(r), "-2", "unlimited paste 5 CHS then 3 + is -2");
  }
  {
    lc::RpnEngine r;
    r.digit('1');
    r.eex();
    type_num(r, "1000001");
    r.enter();
    expect(r.has_error(), "1e1000001 ENTER reports an error");
    expect(r.error_text().find("too big") != std::string::npos ||
               r.error_text().find("too large") != std::string::npos,
           "huge exponent error names the overflow, got " + r.error_text());
    expect(x_of(r) != "0" || r.has_error(), "huge exponent does not silently commit 0");
    expect(r.has_error(), "overflow stays visible instead of a silent 0");
  }
  {
    lc::RpnEngine r;
    r.digit('1');
    r.eex();
    r.chs();
    type_num(r, "1000001");
    r.enter();
    expect(r.has_error(), "1e-1000001 ENTER reports an error");
    expect(!r.x().ok() || r.has_error(), "negative huge exponent does not become a quiet 0");
  }
  {
    lc::Tape tape;
    tape.add_line("NOT 0x0");
    tape.lines[0].programmer = true;
    tape.lines[0].input_base = 16;
    tape.add_rpn_line("3 ENTER", lc::Value::rational(3));
    tape.add_rpn_line("4 +", lc::Value::rational(7));
    tape.recalculate(lc::Engine{}, lc::Options{});
    expect(tape.lines[0].error.empty(), "programmer NOT 0x0 evaluates, " + tape.lines[0].error);
    const lc::TapeMemento snap = tape.capture_memento();
    expect(snap.lines.size() == 3, "memento keeps every line");
    expect(snap.lines[0].programmer && snap.lines[0].input_base == 16, "memento keeps programmer hex");
    expect(snap.lines[1].rpn && snap.lines[1].kind == lc::LineKind::Rpn, "memento keeps the RPN flag");
    tape.clear();
    tape.add_line("NOT 0x0");
    tape.add_line("3 ENTER");
    tape.recalculate(lc::Engine{}, lc::Options{});
    expect(!tape.lines[0].error.empty() || !tape.lines[1].error.empty(),
           "plain restore without metadata breaks programmer or RPN lines");
    tape.restore_memento(snap);
    tape.recalculate(lc::Engine{}, lc::Options{});
    expect(tape.lines.size() == 3, "restore puts the three lines back");
    expect(tape.lines[0].programmer && tape.lines[0].input_base == 16, "restore keeps programmer hex");
    expect(tape.lines[0].error.empty(), "restored NOT 0x0 still evaluates, " + tape.lines[0].error);
    expect(tape.lines[1].rpn && tape.lines[1].kind == lc::LineKind::Rpn, "restored ENTER stays RPN");
    expect(tape.lines[1].error.empty(), "restored RPN ENTER has no syntax error, " + tape.lines[1].error);
    expect(tape.lines[2].rpn && tape.lines[2].result.ok() && tape.lines[2].result.q() == 7,
           "restored RPN + keeps the stored 7");
  }

  if (g_failed) {
    std::cerr << g_failed << " failed, " << g_passed << " passed\n";
    return 1;
  }
  std::cout << "rpn ok " << g_passed << "\n";
  return 0;
}

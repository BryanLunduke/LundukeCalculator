// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 LCOS <lcos@lunduke.com>

#include "date.hpp"
#include "eval.hpp"
#include "lcdfont.hpp"
#include "pagelayout.hpp"
#include "parse.hpp"
#include "tape.hpp"

#include <atomic>
#include <chrono>
#include <cstdint>
#include <iostream>
#include <string>
#include <thread>
#include <vector>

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

bool starts(const std::string& got, const std::string& prefix) {
  return got.size() >= prefix.size() && got.compare(0, prefix.size(), prefix) == 0;
}

void expect_eq(const std::string& got, const std::string& want, const std::string& msg) {
  if (got != want) {
    std::cerr << "FAIL " << msg << "\n  got  [" << got << "]\n  want [" << want << "]\n";
    ++g_failed;
  } else {
    ++g_passed;
  }
}

lc::EvalOutput run(const std::string& expr, const lc::Options& opt = lc::Options()) {
  lc::Engine engine;
  lc::Environment env;
  return engine.evaluate(expr, env, opt);
}

std::string fmt(const std::string& expr, const lc::Options& opt = lc::Options()) {
  lc::EvalOutput out = run(expr, opt);
  if (!out.value.ok()) {
    return "ERR:" + out.value.error();
  }
  return out.value.format(opt.fraction, opt.digits);
}

bool shown_eq(const lc::Value& v, const char* num, const char* den) {
  mpq_class got;
  if (!v.try_shown(got)) return false;
  mpz_class n(num);
  mpz_class d(den);
  mpq_class want(n, d);
  want.canonicalize();
  got.canonicalize();
  return got == want;
}

void test_exact() {
  lc::Options frac = lc::Options();
  frac.fraction = true;
  expect_eq(fmt("0.1 + 0.2"), "0.3", "0.1+0.2 decimal");
  expect(shown_eq(run("0.1 + 0.2").value, "3", "10"), "0.1+0.2 rational");
  expect(run("0.1 + 0.2").value.is_rational(), "0.1+0.2 stays rational");
  expect_eq(fmt("1/3 + 1/6"), "0.5", "1/3+1/6 decimal");
  expect_eq(fmt("1/3 + 1/6", frac), "1/2", "1/3+1/6 fraction");
  expect(shown_eq(run("1/3 + 1/6").value, "1", "2"), "1/3+1/6 rational");
  expect_eq(fmt("2^10"), "1024", "2^10");
  expect_eq(fmt("2^100"),
            "1267650600228229401496703205376",
            "2^100");
  expect_eq(fmt("2^1000"),
            "10715086071862673209484250490600018105614048117055336074437503883703510511249361224931983788156958581275946729175531468251871452856923140435984577574698574803934567774824230985421074605062371141877954182153046474983581941267398767559165543946077062914571196477686542167660429831652624386837205668069376",
            "2^1000");
  expect(run("2^1000").value.is_rational(), "2^1000 exact");
  expect_eq(fmt("(-2)^3"), "-8", "(-2)^3");
  expect_eq(fmt("(-2)^2"), "4", "(-2)^2");
  expect_eq(fmt("2^-3"), "0.125", "2^-3");
  expect_eq(fmt("sqrt(9/4)", frac), "3/2", "sqrt(9/4)");
  expect_eq(fmt("10!"), "3628800", "10!");
  expect_eq(fmt("0!"), "1", "0!");
  expect(fmt("1/0").find("zero") != std::string::npos, "div zero");
  expect(fmt("2^10000000").find("too big") != std::string::npos, "huge power");
  expect(fmt("10001!").find("too big") != std::string::npos, "huge factorial");
  expect(fmt("sqrt(-4)").find("negative") != std::string::npos, "neg sqrt");
  expect(fmt("0^0").find("undefined") != std::string::npos, "0^0");

  lc::Options hi;
  hi.digits = 10000;
  const std::string pi = fmt("pi", hi);
  expect(pi.compare(0, 42, "3.1415926535897932384626433832795028841971") == 0, "pi head");
  int sig = 0;
  for (char c : pi) {
    if (c >= '0' && c <= '9') ++sig;
  }
  expect(sig == 10000, "pi has 10000 significant digits, got " + std::to_string(sig));

  lc::Options d4;
  d4.digits = 4;
  const std::string third = fmt("1/3", d4);
  expect(third.compare(0, 6, "0.3333") == 0, "1/3 starts 0.3333 got " + third);
  expect(!third.empty() && third.back() == "…"[0] ? true : third.find("…") != std::string::npos,
         "1/3 shows the decimal continues: " + third);
}

void test_units_and_dates() {
  expect_eq(fmt("5 ft 11 in in cm"), "180.34 cm", "height in cm");
  expect(shown_eq(run("5 ft 11 in in cm").value, "9017", "50"), "180.34 exact");
  expect_eq(fmt("5 ft"), "5 ft", "5 ft");
  expect_eq(fmt("5 ft 11 in"), "5 ft 11 in", "mixed feet");
  expect_eq(fmt("5 m"), "5 m", "5 meters");
  expect_eq(fmt("5 m in cm"), "500 cm", "meters to cm");
  expect_eq(fmt("3h 40m + 2h 35m"), "6h 15m", "duration sum");
  expect_eq(fmt("3h"), "3 h", "3 hours");
  expect_eq(fmt("40 min"), "40 min", "40 minutes");
  expect_eq(fmt("15% of 84.20"), "12.63", "percent of");
  expect_eq(fmt("84.20 + 15%"), "96.83", "add percent");
  expect_eq(fmt("-5%"), "-5%", "unary minus keeps a percent");
  expect_eq(fmt("(-5)%"), "-5%", "postfix percent of a negative");
  expect_eq(fmt("100 + -5%"), "95", "add a negative percent");
  expect_eq(fmt("100 - 5%"), "95", "subtract a percent");
  expect(run("-5%").value.is_percent, "negative percent stays a percent");
  expect(shown_eq(run("15% of 84.20").value, "1263", "100"), "12.63 exact");
  expect(shown_eq(run("84.20 + 15%").value, "9683", "100"), "96.83 exact");
  expect_eq(fmt("2 GiB in MB"), "2147.483648 MB", "GiB to MB");
  expect_eq(fmt("32 F in C"), "0 °C", "32F");
  expect_eq(fmt("100 C in F"), "212 °F", "100C");
  expect_eq(fmt("0 C in K"), "273.15 K", "0C in K");
  expect_eq(fmt("-40 F in C"), "-40 °C", "-40F");
  expect(fmt("20 C + 5 C").find("Can't add two temperatures") != std::string::npos, "temp add");
  expect_eq(fmt("20 C + 5"), "25 °C", "temp plus plain number");
  const std::string mph = fmt("100 km/h in mph");
  expect(starts(mph, "62.13711922"), "km/h to mph got " + mph);
  expect(mph.find("mph") != std::string::npos, "mph unit");
  expect(shown_eq(run("100 km/h in mph").value, "12500000", "201168"), "mph exact");
  expect(shown_eq(run("350 mi / 11 gal in mpg").value, "350", "11"), "mpg exact");
  const std::string mpg = fmt("350 mi / 11 gal in mpg");
  expect(starts(mpg, "31.818181"), "mpg decimal " + mpg);

  lc::Options opt;
  opt.today_y = 2026;
  opt.today_m = 12;
  opt.today_d = 13;
  expect_eq(fmt("Dec 25 - today", opt), "12 days", "Dec 25 - today");
  expect_eq(fmt("December 25, 2026 - January 1, 2026"), "358 days", "span of year");
  expect_eq(fmt("Mar 1, 2024 - Feb 1, 2024"), "29 days", "leap day span");
  expect_eq(fmt("2026-12-25 - 2026-12-13"), "12 days", "iso dates");
  expect(fmt("Feb 29, 2026").find("isn't") != std::string::npos, "bad leap day");
  expect_eq(fmt("today", opt), "Dec 13, 2026", "today formats");
  expect_eq(fmt("today + 1", opt), "Dec 14, 2026", "tomorrow via add");
  expect(fmt("5 ft + 2 s").find("Can't") != std::string::npos, "unit mismatch");
  expect(fmt("foobar").find("foobar") != std::string::npos, "unknown name");
}

void test_scientific() {
  lc::Options deg;
  deg.degrees = true;
  expect_eq(fmt("sin(30)", deg), "0.5", "sin 30");
  expect_eq(fmt("cos(60)", deg), "0.5", "cos 60");
  expect_eq(fmt("tan(45)", deg), "1", "tan 45");
  expect_eq(fmt("cos(90)", deg), "0", "cos 90");
  const std::string s45 = fmt("sin(45)", deg);
  expect(s45.compare(0, 10, "0.70710678") == 0, "sin 45 " + s45);
  lc::Options rad;
  rad.degrees = false;
  rad.digits = 20;
  const std::string s = fmt("sin(pi/2)", rad);
  expect(s == "1" || s.compare(0, 4, "1.00") == 0 || s == "1", "sin(pi/2) got " + s);
  expect_eq(fmt("log10(1000)"), "3", "log10 1000");
  expect_eq(fmt("log10(0.01)"), "-2", "log10 0.01");
  expect_eq(fmt("ln(1)"), "0", "ln 1");
  expect_eq(fmt("sqrt(4 m^2)"), "2 m", "sqrt area");
  expect(fmt("sin(90 ft)").find("plain") != std::string::npos, "sin of feet");
}

void test_programmer() {
  lc::Options opt;
  opt.programmer = true;
  opt.word_bits = 8;
  opt.word_signed = false;
  expect_eq(fmt("0xFF AND 0x0F", opt), "15", "AND");
  expect_eq(fmt("0xF0 OR 0x0F", opt), "255", "OR");
  expect_eq(fmt("0xFF XOR 0x0F", opt), "240", "XOR");
  expect_eq(fmt("NOT 0", opt), "255", "NOT unsigned");
  expect_eq(fmt("1 << 4", opt), "16", "shl");
  expect_eq(fmt("16 >> 1", opt), "8", "shr");
  expect_eq(fmt("~5", opt), "250", "tilde");
  opt.word_signed = true;
  expect_eq(fmt("NOT 0", opt), "-1", "NOT signed");
  expect_eq(fmt("-8 >> 1", opt), "-4", "arithmetic shr");

  lc::WordView w = lc::word_view(run("255", opt).value, 8, false);
  expect(w.ok, "word view");
  expect_eq(w.hex, "FF", "hex");
  expect_eq(w.oct, "377", "oct");
  expect_eq(w.dec, "255", "dec");
  expect_eq(w.bin, "1111 1111", "bin");
  lc::Options copy_opt;
  copy_opt.programmer = true;
  copy_opt.word_bits = 64;
  copy_opt.word_signed = false;
  const lc::Value copied_word = run("255", copy_opt).value;
  expect_eq(lc::programmer_copy_text(copied_word, 16, 64, false), "0xFF", "HEX copy uses 0x prefix");
  expect_eq(lc::programmer_copy_text(copied_word, 8, 64, false), "0o377", "OCT copy uses 0o prefix");
  expect_eq(lc::programmer_copy_text(copied_word, 2, 64, false), "0b11111111", "BIN copy uses 0b prefix");
  expect_eq(lc::programmer_copy_text(copied_word, 10, 64, false), "255", "DEC copy stays decimal");
  lc::Options hex_in = copy_opt;
  hex_in.input_base = 16;
  hex_in.bare_hex = true;
  expect_eq(fmt("0xFF", hex_in), "255", "pasted 0xFF evaluates in HEX");
  expect_eq(fmt("0xFF"), "255", "pasted 0xFF evaluates in algebraic mode");
  lc::Options oct_in = copy_opt;
  oct_in.input_base = 8;
  expect_eq(fmt("0o377", oct_in), "255", "pasted 0o377 evaluates in OCT");
  lc::Options bin_in = copy_opt;
  bin_in.input_base = 2;
  expect_eq(fmt("0b11111111", bin_in), "255", "pasted 0b11111111 evaluates in BIN");
  expect_eq(fmt("255", copy_opt), "255", "pasted decimal evaluates in DEC");
  expect(w.bits.size() == 8 && w.bits[0] == 1 && w.bits[7] == 1, "bits set");

  lc::WordView s = lc::word_view(run("-1").value, 8, true);
  expect_eq(s.dec, "-1", "signed dec");
  expect_eq(s.hex, "FF", "signed hex");
  expect(s.bits.size() == 8, "8 bits");
  int ones = 0;
  for (int b : s.bits) ones += b;
  expect(ones == 8, "all bits of -1");

  std::vector<int> bits(8, 0);
  bits[0] = 1;
  bits[2] = 1;
  expect_eq(lc::literal_for_bits(bits, 16, false), "0x5", "toggle literal");

  lc::Options wide;
  wide.word_bits = 16;
  lc::WordView h = lc::word_view(run("0x1FF", wide).value, 8, false);
  expect_eq(h.hex, "FF", "masked to 8");
  expect(fmt("0x1FF AND 0xFF", wide).find("255") != std::string::npos ||
              fmt("0x1FF AND 0xFF", wide) == "255",
          "and keeps width");
}

void test_tape_and_nudge() {
  lc::Engine engine;
  lc::Options opt;
  lc::Tape tape;
  tape.add_line("rent = 1450");
  tape.add_line("rent * 12");
  tape.add_line("ans + 1");
  tape.recalculate(engine, opt);
  expect_eq(tape.lines[0].result.format(false, 20), "1450", "rent");
  expect_eq(tape.lines[1].result.format(false, 20), "17400", "rent*12");
  expect_eq(tape.lines[2].result.format(false, 20), "17401", "ans+1");
  expect(tape.lines[0].error.empty() && tape.lines[1].error.empty(), "no errors");

  tape.set_line(0, "rent = 1500");
  tape.recalculate(engine, opt);
  expect_eq(tape.lines[0].result.format(false, 20), "1500", "edited rent");
  expect_eq(tape.lines[1].result.format(false, 20), "18000", "recalc yearly");
  expect_eq(tape.lines[2].result.format(false, 20), "18001", "recalc ans");

  tape.add_line("1+1");
  tape.add_line("ans*10");
  tape.add_line("ans+5");
  tape.recalculate(engine, opt);
  const int n = static_cast<int>(tape.lines.size());
  expect_eq(tape.lines[static_cast<std::size_t>(n - 3)].result.format(false, 20), "2", "middle base");
  expect_eq(tape.lines[static_cast<std::size_t>(n - 2)].result.format(false, 20), "20", "middle*10");
  expect_eq(tape.lines[static_cast<std::size_t>(n - 1)].result.format(false, 20), "25", "middle+5");
  tape.set_line(n - 2, "ans*3");
  tape.recalculate(engine, opt);
  expect_eq(tape.lines[static_cast<std::size_t>(n - 3)].result.format(false, 20), "2", "earlier stays");
  expect_eq(tape.lines[static_cast<std::size_t>(n - 2)].result.format(false, 20), "6", "edited middle");
  expect_eq(tape.lines[static_cast<std::size_t>(n - 1)].result.format(false, 20), "11", "below follows");

  const std::string saved = tape.serialize();
  lc::Tape loaded;
  loaded.deserialize(saved);
  loaded.recalculate(engine, opt);
  expect(loaded.lines.size() == tape.lines.size(), "round trip count");
  expect_eq(loaded.lines.back().result.format(false, 20), "11", "round trip value");

  auto spans = lc::number_spans("rent = 1450");
  expect(spans.size() == 1, "one number");
  expect_eq(lc::nudge_span("rent = 1450", spans[0], 1), "rent = 1451", "nudge int");
  auto money = lc::number_spans("price = 84.20");
  expect_eq(lc::nudge_span("price = 84.20", money[0], 1), "price = 84.21", "nudge cents");
  auto hex = lc::number_spans("0x10");
  expect_eq(lc::nudge_span("0x10", hex[0], 1), "0x11", "nudge hex");
  expect_eq(lc::nudge_literal("10.00", -1), "9.99", "nudge borrow");

  lc::Tape scrub;
  scrub.add_line("rent = 1450");
  scrub.add_line("rent * 12");
  auto sp = lc::number_spans(scrub.lines[0].input);
  scrub.set_line(0, lc::nudge_span(scrub.lines[0].input, sp[0], 50));
  scrub.recalculate(engine, opt);
  expect_eq(scrub.lines[0].input, "rent = 1500", "scrubbed text");
  expect_eq(scrub.lines[1].result.format(false, 20), "18000", "scrub recalc");

  int y = 0;
  int m = 0;
  int d = 0;
  lc::civil_from_days(lc::days_from_civil(2026, 12, 13), y, m, d);
  expect(y == 2026 && m == 12 && d == 13, "civil roundtrip");
  expect(lc::days_from_civil(1970, 1, 1) == 0, "epoch");
  expect(lc::days_from_civil(2024, 3, 1) - lc::days_from_civil(2024, 2, 1) == 29, "leap days");
}

void test_qa_fixes() {
  expect(fmt("2^-9223372036854775808").find("too big") != std::string::npos, "long-min power");
  expect(fmt("10^-9223372036854775808").find("too big") != std::string::npos, "long-min power base 10");

  lc::Options rad;
  rad.degrees = false;
  expect_eq(fmt("sin(pi)", rad), "0", "sin pi");
  expect_eq(fmt("cos(pi/2)", rad), "0", "cos pi/2");
  expect_eq(fmt("tan(pi)", rad), "0", "tan pi");
  expect(fmt("sin(0.000000001)", rad).find("e-") != std::string::npos ||
              fmt("sin(0.000000001)", rad).find("0.000000001") == 0,
          "tiny sin kept");

  expect_eq(fmt("2026-2-28"), "Feb 28, 2026", "short iso day");
  expect_eq(fmt("2026-9-30"), "Sep 30, 2026", "short iso sep");
  expect_eq(fmt("2026-10-5"), "Oct 5, 2026", "short iso oct");
  expect_eq(fmt("2026-12"), "2014", "year minus month stays arithmetic");
  expect_eq(fmt("2026-2-28 - 2026-1-1"), "58 days", "two short iso dates");

  const std::string juxtaposed = fmt("2pi^2", rad);
  const std::string explicit_mul = fmt("2*pi^2", rad);
  expect(juxtaposed == explicit_mul, "2pi^2 matches 2*pi^2, got " + juxtaposed + " vs " + explicit_mul);
  expect(fmt("2^3pi", rad).substr(0, 4) == fmt("2^3*pi", rad).substr(0, 4), "2^3pi matches 2^3*pi");

  expect_eq(fmt("6×7"), "42", "unicode times");
  expect_eq(fmt("8÷2"), "4", "unicode divide");
  expect_eq(fmt("3h40m"), "3h 40m", "compact duration");
  expect_eq(fmt("3h40m + 2h35m"), "6h 15m", "compact duration sum");
  expect_eq(fmt("5ft11in"), "5 ft 11 in", "compact feet");
  expect(fmt("5 m + 2 s").find("Can't") != std::string::npos, "meters plus seconds");

  expect_eq(fmt("5 mod -3"), "-1", "mod negative divisor");
  expect_eq(fmt("5.5 mod -3"), "-0.5", "fractional mod");
  expect_eq(fmt("-5 mod -3"), "-2", "both negative mod");
  expect_eq(fmt("-10 mod 3"), "2", "negative dividend mod");

  expect(fmt("min(1 kg, 1 m)").find("same") != std::string::npos, "min mixed units");
  expect_eq(fmt("min(5 ft, 1 m)"), "1 m", "min compatible lengths");
  expect_eq(fmt("max(1 ft, 2 ft)"), "2 ft", "max feet");

  expect_eq(fmt("(-8)^(1/3)"), "-2", "cube root negative");
  expect_eq(fmt("(-32)^(1/5)"), "-2", "fifth root negative");
  expect_eq(fmt("(-8)^(2/3)"), "4", "even numerator odd root");
  expect(fmt("(-4)^(1/2)").find("isn't real") != std::string::npos, "even root negative");

  expect_eq(fmt("atan2(0, 1)"), "0", "atan2 east");
  expect_eq(fmt("atan2(1, 0)"), "90", "atan2 north");
  expect_eq(fmt("atan2(1, 1)"), "45", "atan2 northeast");
  expect_eq(fmt("atan2(0, -1)"), "180", "atan2 west");
  expect_eq(fmt("atan2(-1, 0)"), "-90", "atan2 south");
  expect(fmt("atan2(0, 0)").find("undefined") != std::string::npos, "atan2 origin");

  lc::Options dated;
  dated.today_y = 2026;
  dated.today_m = 12;
  dated.today_d = 13;
  expect_eq(fmt("today + 1 year", dated), "Dec 13, 2027", "plus a year");
  expect_eq(fmt("today - 1 year", dated), "Dec 13, 2025", "minus a year");
  expect_eq(fmt("Feb 29, 2024 + 1 year"), "Feb 28, 2025", "leap day plus year");
  expect_eq(fmt("Jan 31, 2026 + 1 month"), "Feb 28, 2026", "month end clamp");
  expect_eq(fmt("Jan 31, 2024 + 1 month"), "Feb 29, 2024", "leap month clamp");
  expect_eq(fmt("Mar 31 + 1 month", dated), "Apr 30, 2026", "31st clamps");
  expect_eq(fmt("(20 C - 10 C) + 20 C"), "30 °C", "delta on the left");
  expect_eq(fmt("20 C + (20 C - 10 C)"), "30 °C", "delta on the right");

  lc::Options prog;
  prog.programmer = true;
  prog.word_bits = 8;
  prog.word_signed = false;
  prog.input_base = 10;
  expect_eq(fmt("255+1", prog), "256", "8-bit add stays exact");
  expect_eq(lc::format_programmer(run("255+1", prog).value, 10, 8, false, false), "0", "8-bit view wraps");
  expect_eq(fmt("0xFF+1", prog), "256", "hex add stays exact");
  prog.word_signed = true;
  expect_eq(fmt("127+1", prog), "128", "signed add stays exact");
  expect_eq(lc::format_programmer(run("127+1", prog).value, 10, 8, true, false), "-128", "signed view wraps");
  prog.word_signed = false;
  prog.word_bits = 64;
  prog.input_base = 16;
  prog.bare_hex = false;
  expect_eq(fmt("10", prog), "16", "hex base ten");
  expect_eq(fmt("FF", prog), "255", "hex word");
  expect_eq(fmt("B", prog), "11", "hex digit B");
  expect_eq(fmt("1C", prog), "28", "hex 1C");
  expect_eq(fmt("E", prog), "14", "hex E not euler");
  expect_eq(fmt("5 ft", prog), "5 ft", "unit still works in hex mode");
  prog.input_base = 8;
  expect_eq(fmt("10", prog), "8", "octal ten");
  expect(fmt("8", prog).find("digit") != std::string::npos, "octal digit 8");
  prog.input_base = 2;
  expect_eq(fmt("1010", prog), "10", "binary 1010");
  expect(fmt("2", prog).find("digit") != std::string::npos, "binary digit 2");

  expect_eq(lc::canonicalize_input("FF", 16), "0xFF", "canon hex word");
  expect_eq(lc::canonicalize_input("10", 16), "0x10", "canon hex digits");
  expect_eq(lc::canonicalize_input("10", 8), "0o10", "canon octal");
  expect_eq(lc::canonicalize_input("1010", 2), "0b1010", "canon binary");

  const lc::Value third = run("1/3").value;
  const std::string editable = third.edit_text(false, 20);
  expect(editable.find("…") == std::string::npos, "copy has no ellipsis: " + editable);
  expect(shown_eq(run(editable).value, "1", "3"), "copied third parses");

  const lc::PagePlan letter = lc::plan_pages(40, 792);
  expect(letter.top == 36, "print starts with the first line, not a title");
  expect(letter.lines_per_page == 22, "letter page holds the rows");
  expect(letter.pages == 2, "40 lines are two pages");
  bool fits = true;
  for (int i = 0; i < 40; ++i) {
    const int on_page = i % letter.lines_per_page;
    if (!lc::line_fits(letter, on_page, 792)) fits = false;
  }
  expect(fits, "every taped line lands on the page");
  expect(lc::plan_pages(0, 792).pages == 1, "empty tape still one page");
}

void test_round3() {
  lc::Options o;
  o.today_y = 2026;
  o.today_m = 12;
  o.today_d = 13;

  std::string sum;
  sum.reserve(80000);
  for (int i = 0; i < 19999; ++i) sum += "1+";
  sum += "1";
  expect_eq(fmt(sum), "20000", "20000-term sum");

  expect(fmt("today + 357913941 year", o).find("outside") != std::string::npos, "huge year shift");
  expect_eq(fmt("4294967300 months"), "4294967300 months", "wide month count");
  expect(fmt("today + 4294967300 months", o).find("outside") != std::string::npos, "huge month shift");
  expect_eq(fmt("2000000000 months + 2000000000 months"), "4000000000 months", "month add no wrap");

  lc::Options rad;
  rad.degrees = false;
  expect(fmt("tan(pi/2)", rad).find("undefined") != std::string::npos, "tan pi/2");
  expect(fmt("tan(-pi/2)", rad).find("undefined") != std::string::npos, "tan -pi/2");
  expect(fmt("tan(3*pi/2)", rad).find("undefined") != std::string::npos, "tan 3pi/2");
  expect(fmt("tan(90)").find("undefined") != std::string::npos, "tan 90 still");
  expect(fmt("tan(1)", rad).find("undefined") == std::string::npos, "tan 1 rad defined");

  expect(fmt("20 C + 20 C").find("Can't add two temperatures") != std::string::npos, "two temps");
  expect(fmt("100 F + 100 C").find("Can't add two temperatures") != std::string::npos, "F plus C");
  expect_eq(fmt("20 C + 5"), "25 °C", "temp plus number");
  expect_eq(fmt("20 C - 10 C"), "10 °C", "temp difference");
  expect_eq(fmt("(20 C - 10 C) + 20 C"), "30 °C", "delta plus temp");

  expect_eq(fmt("abs(-5 C)"), "5 °C", "abs celsius");
  expect_eq(fmt("abs(-40 F)"), "40 °F", "abs fahrenheit");
  expect(fmt("abs(-300 C)").find("absolute zero") != std::string::npos, "abs of a temperature below zero is rejected");
  expect_eq(fmt("abs(-40 C)"), "40 °C", "abs of a valid cold temperature");

  expect_eq(fmt("5 ft mod 2 ft"), "1 ft", "mod feet");
  expect_eq(fmt("5 m mod 2 m"), "1 m", "mod meters");
  expect_eq(fmt("5 mod -3"), "-1", "mod still floored");

  expect_eq(fmt("-(5 ft 11 in)"), "-5 ft 11 in", "negate mixed length");
  expect_eq(fmt("-5 ft"), "-5 ft", "negate feet");

  expect_eq(fmt("10 km/h * 2 h"), "20 km", "cancel hour");
  expect_eq(fmt("(10 km/h * 2 h) to m"), "20000 m", "cancelled to meters");
  expect_eq(fmt("4 m / 2 s"), "2 m/s", "speed quotient");
  expect_eq(fmt("2 m * 3 m"), "6 m^2", "area product");

  expect_eq(fmt("15% + 84.20"), "96.83", "percent on the left");
  expect_eq(fmt("84.20 + 15%"), "96.83", "percent on the right");
  expect_eq(fmt("84.20 - 15%"), "71.57", "subtract percent");
  expect_eq(fmt("200% - 50%"), "150%", "percent minus percent");
  expect_eq(fmt("200% + 50%"), "250%", "percent plus percent");
  expect_eq(fmt("5 ft + 15%"), "5.75 ft", "percent of a length");

  expect_eq(fmt("1/2 s"), "0.5 s", "half a second");
  expect_eq(fmt("1/2s"), "0.5 s", "half a second jammed");
  expect_eq(fmt("(1/2) s"), "0.5 s", "explicit half second");
  expect(fmt("1/(2 s)").find("1/s") != std::string::npos, "explicit reciprocal");
  expect_eq(fmt("100 km/h in mph").substr(0, 4), "62.1", "km/h still speed");

  expect_eq(fmt("Jan 31, 2026 + 1 month - 1 month"), "Jan 31, 2026", "month round trip");
  expect_eq(fmt("Jan 31, 2026 + 1 month + 1 month"), "Mar 31, 2026", "anchored two months");
  expect_eq(fmt("Jan 31, 2026 + 1 month"), "Feb 28, 2026", "clamp one month");
  expect_eq(fmt("Feb 29, 2024 + 1 year"), "Feb 28, 2025", "leap plus year");

  lc::Options p8;
  p8.programmer = true;
  p8.word_bits = 8;
  p8.word_signed = false;
  expect_eq(fmt("255.5+1", p8), "256.5", "sum stays exact");
  expect_eq(lc::format_programmer(run("255.5+1", p8).value, 10, 8, false, false), "0", "view truncates then wraps");
  expect_eq(fmt("1.9", p8), "1.9", "fraction stays exact");
  expect_eq(lc::format_programmer(run("1.9", p8).value, 10, 8, false, false), "1", "truncate toward zero");
  p8.word_signed = true;
  expect_eq(lc::format_programmer(run("-1.9", p8).value, 10, 8, true, false), "-1", "truncate negative");
  p8.word_signed = false;
  p8.word_bits = 64;
  p8.input_base = 10;
  p8.bare_hex = false;
  expect(fmt("FF", p8).find("FF") != std::string::npos, "decimal prog FF is not hex");
  expect(fmt("A", p8).find("A") != std::string::npos, "decimal prog A is not hex");
  p8.input_base = 16;
  expect_eq(fmt("FF", p8), "255", "hex base FF");
  expect_eq(fmt("B", p8), "11", "hex base B");

  expect(fmt("2e").substr(0, 4) == "5.43", "2e is 2*e got " + fmt("2e").substr(0, 12));
  expect_eq(fmt("1e2"), "100", "scientific notation");
  expect_eq(fmt("2.5e-1"), "0.25", "signed exponent");

  expect_eq(fmt("5km2"), "5 km^2", "jammed km2");
  expect_eq(fmt("5 m2"), "5 m^2", "m2 unit");
  expect(fmt("exp(100000)").find("too big") != std::string::npos, "exp too big");
  expect(fmt("sinh(10000)").find("too big") != std::string::npos, "sinh too big");
  expect_eq(fmt("exp(0)"), "1", "exp zero");
  expect_eq(fmt("sinh(0)"), "0", "sinh zero");
}

void test_preview_and_bindings() {
  lc::Engine engine;
  lc::Environment env;
  lc::Options opt;
  engine.evaluate("rent = 10", env, opt);
  lc::EvalOutput preview = engine.preview("rent = 99", env, opt);
  expect_eq(preview.value.format(false, 20), "99", "preview value");
  expect(env.vars["rent"].format(false, 20) == "10", "preview does not assign");
  lc::EvalOutput with = engine.evaluate_with("x^2 + 1", env, "x", lc::Value::rational(3), opt);
  expect_eq(with.value.format(false, 20), "10", "evaluate_with for a future grapher");
  expect(fmt("2pi").compare(0, 4, "6.28") == 0, "implicit pi " + fmt("2pi"));
  expect_eq(fmt("2(3+4)"), "14", "implicit paren");
}

void test_round3_fixes() {
  lc::Engine engine;
  lc::Options qword;
  qword.programmer = true;
  qword.word_bits = 64;
  qword.digits = 20;

  lc::Tape tape;
  tape.add_line("NOT 0");
  tape.lines[0].programmer = true;
  tape.lines[0].input_base = 10;
  tape.lines[0].word_bits = 8;
  tape.lines[0].word_signed = false;
  tape.add_line("1 shl 8");
  tape.lines[1].programmer = true;
  tape.lines[1].input_base = 10;
  tape.lines[1].word_bits = 8;
  tape.lines[1].word_signed = false;
  tape.recalculate(engine, qword);
  expect(tape.lines[0].error.empty(), "BYTE NOT 0 evaluates under a QWORD recalc, " + tape.lines[0].error);
  expect_eq(tape.lines[0].result.format(false, 20), "255", "BYTE NOT 0 stays 255 after QWORD recalc");
  expect(tape.lines[1].error.empty(), "BYTE 1 shl 8 evaluates under a QWORD recalc, " + tape.lines[1].error);
  expect_eq(tape.lines[1].result.format(false, 20), "0", "BYTE 1 shl 8 stays 0 after QWORD recalc");

  const lc::TapeMemento snap = tape.capture_memento();
  expect(snap.lines[0].word_bits == 8 && !snap.lines[0].word_signed, "memento keeps BYTE width");
  tape.lines[0].word_bits = 64;
  tape.restore_memento(snap);
  expect(tape.lines[0].word_bits == 8, "restore puts BYTE width back");

  const std::string saved = tape.serialize();
  expect(saved.find("#lc-mode 10 1 8 0") != std::string::npos, "BYTE width is stored on the tape");
  lc::Tape loaded;
  loaded.deserialize(saved);
  expect(loaded.lines.size() == 2, "width metadata is not a tape row");
  expect(loaded.lines[0].programmer && loaded.lines[0].word_bits == 8, "BYTE width reloads");
  loaded.recalculate(engine, qword);
  expect_eq(loaded.lines[0].result.format(false, 20), "255", "reloaded BYTE NOT 0 stays 255");
  expect_eq(loaded.lines[1].result.format(false, 20), "0", "reloaded BYTE shift stays 0");

  lc::Tape legacy;
  legacy.deserialize("# lunduke-calculator tape 2\n#lc-mode 16 1\nFF\n");
  expect(legacy.lines.size() == 1 && legacy.lines[0].programmer && legacy.lines[0].input_base == 16,
         "legacy mode line without width still loads");
  expect(legacy.lines[0].word_bits == 64, "legacy programmer line defaults to QWORD");
}

}  // namespace

void test_release_12_impl(int& passed, int& failed);

void test_lcd_font() {
  const char* needed = "0123456789ABCDEF+-*/^()=.,%Error ";
  for (const char* p = needed; *p; ++p) {
    std::uint8_t rows[7] = {};
    const bool ok = lc::lcd_glyph(static_cast<unsigned char>(*p), rows);
    int lit = 0;
    for (int i = 0; i < 7; ++i) lit += rows[i] != 0;
    expect(ok && (*p == ' ' || lit > 0), std::string("lcd glyph ") + *p);
  }
  const unsigned specials[] = {0x00B0, 0x2212, 0x00D7, 0x00F7, 0x2026, 0x03C0};
  for (unsigned code : specials) {
    std::uint8_t rows[7] = {};
    int lit = 0;
    const bool ok = lc::lcd_glyph(code, rows);
    for (int i = 0; i < 7; ++i) lit += rows[i] != 0;
    expect(ok && lit > 0, "lcd special " + std::to_string(code));
  }
  std::uint8_t ellipsis[7] = {};
  expect(lc::lcd_glyph(0x2026, ellipsis), "ellipsis glyph");
  expect(ellipsis[0] == 0 && ellipsis[6] == 0, "ellipsis is not a baseline dash");
  expect(ellipsis[2] == 0x15 && ellipsis[3] == 0x15, "ellipsis is three middle dots");
  expect((ellipsis[2] & 0x0A) == 0, "ellipsis dots stay separated");
  expect(lc::lcd_marker_text_left(10, 2, 2) == 10 + lc::kLcdAdvance * 2 * 2,
         "overflow marker reserves one glyph cell");
  // 23 glyphs (0. + 20 threes + ellipsis) fit at scale 1 in an 800x600 glass.
  std::vector<unsigned> third(23, static_cast<unsigned>('3'));
  third[0] = '0';
  third[1] = '.';
  third.back() = 0x2026;
  const int inner = 440;
  const lc::LcdFit fit = lc::fit_lcd_glyphs(third, 3, 1, 2, inner);
  expect(fit.codes == third, "1/3 glyphs fit without ellipsis cut");
  expect(fit.scale >= 1 && lc::lcd_text_px(static_cast<int>(fit.codes.size()), fit.scale, 2) <= inner,
         "1/3 scale fits the glass");
  std::vector<unsigned> huge(40000, static_cast<unsigned>('9'));
  const auto t0 = std::chrono::steady_clock::now();
  const lc::LcdFit cut = lc::fit_lcd_glyphs(huge, 3, 1, 2, inner);
  const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
  expect(cut.codes.size() < 80 && !cut.codes.empty() && cut.codes.back() == 0x2026, "long fit ellipsizes once");
  expect(ms < 5.0, "long fit stays linear, ms=" + std::to_string(ms));
}

void test_lcd_align() {
  auto codes = [](const char* text) {
    std::vector<unsigned> out;
    for (const char* p = text; *p; ++p) out.push_back(static_cast<unsigned char>(*p));
    return out;
  };
  expect(lc::lcd_glyph_right_col('0') == 4, "0 uses the right column");
  expect(lc::lcd_glyph_right_col('8') == 4, "8 uses the right column");
  expect(lc::lcd_glyph_right_col('1') == 3, "1 leaves the right column dark");
  expect(lc::lcd_glyph_right_col('.') == 3, "decimal point leaves the right column dark");
  expect(lc::lcd_glyph_right_col(' ') == -1, "space has no ink");
  expect(lc::lcd_glyph_right_col('-') == 4, "minus is full width");
  expect(lc::lcd_glyph_right_col(200) == 4, "unknown glyph box is full width");
  expect(lc::lcd_ink_px(lc::lcd_ink_cols(codes("888"), false, -1), 3, 2) == lc::lcd_text_px(3, 3, 2),
         "full-width digits keep the cell measure");
  expect(lc::lcd_ink_cols(codes("1"), false, -1) + 1 == lc::lcd_ink_cols(codes("8"), false, -1),
         "1 is one column narrower than 8");

  const int grid = 3;
  const int pitch = 2;
  const int left = grid + pitch * 2;
  const int edge = 400;
  auto place = [&](const char* text, int scale, int at_edge, bool cursor, int cursor_at) {
    return lc::lcd_place(codes(text), scale, pitch, grid, left, at_edge, true, cursor, cursor_at, pitch);
  };
  const lc::LcdAlign twenty = place("20", 3, edge, false, -1);
  const lc::LcdAlign twenty_one = place("21", 3, edge, false, -1);
  const lc::LcdAlign padded = place("21 ", 3, edge, false, -1);
  const lc::LcdAlign decimal = place("2.", 3, edge, false, -1);
  const lc::LcdAlign negative = place("-1", 1, edge, false, -1);
  const lc::LcdAlign small = place("20", 1, edge, false, -1);
  expect(twenty.right == twenty_one.right && twenty_one.right == padded.right && padded.right == decimal.right &&
             decimal.right == negative.right && negative.right == small.right,
         "expression and result share one right edge");
  expect(twenty_one.origin == twenty.origin + 3 * pitch, "trailing 1 closes the empty column");
  expect(padded.origin == twenty_one.origin && padded.ink_px == twenty_one.ink_px, "trailing space adds no gap");
  expect(twenty_one.origin + twenty_one.ink_px == twenty_one.right, "lit pixels end on the margin");
  expect((twenty.right - grid) % pitch == 0, "margin sits on the dot grid");
  expect(twenty.right <= edge - pitch && edge - pitch - twenty.right < pitch, "snap keeps a whole dot of margin");
  expect((twenty.origin - grid) % pitch == 0 && (small.origin - grid) % pitch == 0, "both scales start on a dot");

  int previous = -1;
  for (int width = 180; width < 220; ++width) {
    const lc::LcdAlign run = place("21", 3, width, false, -1);
    expect((run.right - grid) % pitch == 0, "every window width stays on the grid");
    expect(run.origin + run.ink_px == run.right, "ink meets the margin");
    if (previous >= 0) {
      const int delta = run.right - previous;
      expect(delta == 0 || delta == pitch, "a 1px wider window does not open a 1px gap");
    }
    previous = run.right;
  }

  const lc::LcdAlign caret_one = place("1", 3, edge, true, 1);
  const lc::LcdAlign caret_eight = place("8", 3, edge, true, 1);
  expect(caret_one.origin == caret_eight.origin && caret_one.ink_px == caret_eight.ink_px,
         "the cursor block shares a right edge");
  expect(lc::lcd_scroll(caret_one.origin, caret_one.ink_px, caret_one.right) == 0, "a short entry does not scroll");
  const int caret_px = (40 * lc::kLcdAdvance + lc::kLcdCols) * 3 * pitch;
  const int scroll = lc::lcd_scroll(left, caret_px, twenty.right);
  expect(scroll == left + caret_px - twenty.right, "a long entry keeps the caret on the margin");
  expect((twenty.right - (left + caret_px - scroll)) == 0, "scrolled caret still ends on the margin");
  expect(lc::lcd_entry_scroll(left, caret_px, twenty.right, true) == 0,
         "a caret left at the end keeps the leading digits");
  expect(lc::lcd_entry_scroll(left, caret_px, twenty.right, false) == scroll,
         "a moved caret still scrolls into view");
}

void test_audit_round() {
  expect_eq(fmt("(2^64) AND (2^64)"), "18446744073709551616", "AND stays exact outside programmer");
  expect_eq(fmt("(2^64+5) OR 0"), "18446744073709551621", "OR stays exact outside programmer");
  expect_eq(fmt("sqrt(2)*sqrt(2)"), "2", "sqrt product snaps to 2");
  expect_eq(fmt("sqrt(2)^2"), "2", "sqrt squared stays 2");
  expect(fmt("sqrt(2)*sqrt(3)") != "2", "unrelated roots stay irrational");

  lc::Options byte;
  byte.programmer = true;
  byte.word_bits = 8;
  byte.word_signed = false;
  expect_eq(fmt("300 OR 1", byte), "301", "BYTE OR stores the exact integer");
  expect_eq(lc::format_programmer(run("300 OR 1", byte).value, 10, 8, false, false), "45",
            "BYTE view of 301 is 45");
  expect_eq(fmt("NOT 300", byte), "211", "NOT still wraps inside the programmer word");
  expect_eq(fmt("1 shl 8", byte), "0", "shl still wraps inside the programmer word");
  expect_eq(fmt("255 AND 15", byte), "15", "AND of in-range bytes stays 15");

  const std::string pow1000 = fmt("2^1000");
  expect_eq(lc::lcd_scientific_integer(pow1000, 12), "1.07150860719e301", "2^1000 rounds on the LCD");
  expect_eq(lc::lcd_scientific_integer(pow1000, 20), "1.0715086071862673209e301",
            "2^1000 follows a 20-digit LCD setting");
  expect_eq(lc::lcd_scientific_integer(lc::group_digits(pow1000), 20), "1.0715086071862673209e301",
            "grouped wide integers still convert for the LCD");
  expect(!lc::lcd_is_wide_integer("1111 1111 1111 1111"), "grouped binary is not a wide decimal");
  expect(lc::lcd_is_wide_integer(pow1000), "2^1000 is a wide decimal");
  expect(lc::lcd_is_wide_integer(lc::group_digits(pow1000)), "comma grouping still marks a wide decimal");
  expect_eq(fmt("5!"), "120", "postfix factorial");
  expect_eq(fmt("(2+3)^2"), "25", "squared sum");
  expect_eq(fmt("(2+3)^(-1)"), "0.2", "reciprocal of a sum");
  std::uint8_t rows[7] = {};
  expect(lc::lcd_glyph(0x03C0, rows), "pi has an LCD glyph");
  int lit = 0;
  for (int i = 0; i < 7; ++i) lit += rows[i] != 0;
  expect(lit > 0, "pi glyph has ink");
  expect(lc::lcd_glyph(0x00D7, rows) && lc::lcd_glyph(0x00F7, rows) && lc::lcd_glyph(0x2212, rows),
         "multiply divide and minus glyphs stay present");
  std::uint8_t ellipsis_rows[7] = {};
  expect(lc::lcd_glyph(0x2026, ellipsis_rows) && ellipsis_rows[2] == 0x15 && ellipsis_rows[6] == 0,
         "overflow marker stays a middle ellipsis");
}

void test_display_rounding() {
  lc::Options two;
  two.digits = 2;
  expect_eq(fmt("0.996", two), "1.0…", "0.996 at 2 digits");
  expect_eq(run("0.996", two).value.edit_text(false, 2), "0.996", "copy of rounded 0.996");
  expect_eq(fmt("9.95", two), "10…", "9.95 at 2 digits");
  expect_eq(run("9.95", two).value.edit_text(false, 2), "9.95", "copy of rounded 9.95");
  expect_eq(fmt("99.5", two), "1.0e2…", "99.5 at 2 digits");
  expect_eq(run("99.5", two).value.edit_text(false, 2), "99.5", "copy of rounded 99.5");
  expect_eq(fmt("1.5", lc::Options{}), "1.5", "1.5 at 20 digits stays exact");
  lc::Options one;
  one.digits = 1;
  expect_eq(fmt("1.5", one), "2…", "1.5 at 1 digit");
  expect_eq(run("1.5", one).value.edit_text(false, 1), "1.5", "copy of rounded 1.5");
  lc::Options twenty;
  twenty.digits = 20;
  expect_eq(fmt("999999999999999999995/100000000000000000000", twenty), "10.000000000000000000…",
            "carry to 10 at 20 digits");
  const std::string tiny = fmt("10^-80", twenty);
  expect(tiny.find("e-80") != std::string::npos && tiny.size() < 16, "10^-80 scientific " + tiny);
  expect(tiny.find("00000000000000000000") == std::string::npos, "10^-80 is not a zero run");
  const std::string small = fmt("10^-100030", twenty);
  expect(small.find('e') != std::string::npos && small.size() < 24, "past the old zero cap " + small);
}

void test_large_trig() {
  lc::Options deg;
  deg.degrees = true;
  deg.digits = 20;
  expect_eq(fmt("sin(10^40)", deg), "-0.98480775301220805937", "sin 10^40 deg");
  expect_eq(fmt("sin(10^50)", deg), "-0.98480775301220805937", "sin 10^50 deg");
  expect_eq(fmt("sin(2^200)", deg), "-0.97029572627599647231", "sin 2^200 deg");
  expect_eq(fmt("cos(10^40)", deg), "0.17364817766693034885", "cos 10^40 deg");
  expect_eq(fmt("sin(180)", deg), "0", "sin 180 still exact");
  expect_eq(fmt("sin(360*10^15+30)", deg), "0.5", "sin of a reduced exact angle");
}

void test_tape_keeps_entry_base() {
  lc::Engine engine;
  lc::Tape tape;
  tape.add_line("2^100");
  tape.lines[0].input_base = 10;
  tape.lines[0].programmer = false;
  tape.add_line("32 F in C");
  tape.lines[1].input_base = 10;
  tape.lines[1].programmer = false;
  lc::Options basic;
  basic.digits = 20;
  tape.recalculate(engine, basic);
  expect_eq(tape.lines[0].result.format(false, 20), "1267650600228229401496703205376", "basic power");
  expect(tape.lines[1].error.empty(), "basic temperature " + tape.lines[1].error);
  expect_eq(tape.lines[1].result.format(false, 20), "0 °C", "32 F");

  lc::Options prog;
  prog.programmer = true;
  prog.input_base = 16;
  prog.bare_hex = true;
  prog.word_bits = 8;
  prog.word_signed = false;
  prog.digits = 20;
  tape.recalculate(engine, prog);
  expect(tape.lines[0].error.empty(), "power survives hex recalc " + tape.lines[0].error);
  expect_eq(tape.lines[0].result.format(false, 20), "1267650600228229401496703205376", "power not masked");
  expect(tape.lines[1].error.empty(), "temperature survives hex recalc " + tape.lines[1].error);
  expect_eq(tape.lines[1].result.format(false, 20), "0 °C", "temperature after word change");

  tape.add_line("FF");
  tape.lines.back().input_base = 16;
  tape.lines.back().programmer = true;
  tape.recalculate(engine, basic);
  expect(tape.lines.back().error.empty(), "hex line " + tape.lines.back().error);
  expect_eq(tape.lines.back().result.format(false, 20), "255", "FF entered in hex");
  expect_eq(tape.lines[0].result.format(false, 20), "1267650600228229401496703205376", "basic line after return");
  expect_eq(tape.lines[1].result.format(false, 20), "0 °C", "temperature after return");

  const lc::WordView masked = lc::word_view(tape.lines[0].result, 16, false);
  expect(masked.ok && masked.dec == "0", "display mask of 2^100 at 16 bits");
}

void test_programmer_exact_store() {
  lc::Engine engine;
  lc::Tape tape;
  tape.add_line("300");
  tape.lines[0].input_base = 10;
  tape.lines[0].programmer = true;
  lc::Options byte;
  byte.programmer = true;
  byte.word_bits = 8;
  byte.word_signed = false;
  byte.digits = 20;
  tape.recalculate(engine, byte);
  expect_eq(tape.lines[0].result.format(false, 20), "300", "BYTE stores 300");
  expect_eq(lc::format_programmer(tape.lines[0].result, 10, 8, false, false), "44", "BYTE shows 44");
  expect_eq(lc::format_programmer(tape.lines[0].result, 16, 8, false, false), "2C", "BYTE hex is 2C");
  expect_eq(lc::format_programmer(tape.lines[0].result, 16, 64, false, false), "12C", "QWORD hex is 12C");
  expect_eq(lc::format_programmer(tape.lines[0].result, 10, 64, false, false), "300", "QWORD shows 300");

  lc::Options basic;
  basic.programmer = false;
  basic.word_bits = 64;
  basic.digits = 20;
  tape.recalculate(engine, basic);
  expect_eq(tape.lines[0].result.format(false, 20), "300", "Basic stores 300");
  tape.add_line("ans+1");
  tape.lines.back().programmer = false;
  tape.lines.back().input_base = 10;
  tape.recalculate(engine, basic);
  expect_eq(tape.lines.back().result.format(false, 20), "301", "ans+1 in Basic is 301");

  // Inside Programmer the stored ans is still exact. BYTE shows the view.
  lc::Environment env;
  lc::EvalOutput first = engine.evaluate("300", env, byte);
  env.ans = first.value;
  env.has_ans = true;
  lc::EvalOutput next = engine.evaluate("ans+1", env, byte);
  expect_eq(next.value.format(false, 20), "301", "ans+1 in BYTE stores 301");
  expect_eq(lc::format_programmer(next.value, 10, 8, false, false), "45", "BYTE view of 301 is 45");
  env.ans = first.value;
  lc::Options qword = byte;
  qword.word_bits = 64;
  lc::EvalOutput wide = engine.evaluate("ans+1", env, qword);
  expect_eq(wide.value.format(false, 20), "301", "ans+1 after QWORD is 301");
  expect_eq(lc::format_programmer(wide.value, 10, 64, false, false), "301", "QWORD shows 301");
}

void test_shifts_outside_programmer() {
  expect_eq(fmt("1 shl 64"), "18446744073709551616", "exact shl 64");
  expect_eq(fmt("1 shl 100"), "1267650600228229401496703205376", "exact shl 100");
  expect_eq(fmt("1 shr 3"), "0", "exact shr of 1");
  expect_eq(fmt("-8 shr 1"), "-4", "exact arithmetic shr");
  expect(fmt("not 0").find("Programmer") != std::string::npos, "not outside programmer");
  expect(fmt("NOT 0").find("Programmer") != std::string::npos, "NOT outside programmer");
  lc::Options prog;
  prog.programmer = true;
  prog.word_bits = 8;
  prog.word_signed = false;
  expect_eq(fmt("not 0", prog), "255", "not in programmer wraps");
  expect_eq(fmt("1 shl 4", prog), "16", "shl in programmer wraps inside the word");
  expect_eq(fmt("1 shl 8", prog), "0", "shl by the word width is 0");
}

void test_unit_exponent_range() {
  expect(fmt("5 m^4294967298").find("out of range") != std::string::npos, "huge unit exponent");
  expect(fmt("5 m^4294967297").find("out of range") != std::string::npos, "2^32+1 is not m^1");
  expect(fmt("5 ft^4294967298").find("out of range") != std::string::npos, "huge foot exponent");
  expect_eq(fmt("5 m^2"), "5 m^2", "m^2 still works");
  expect_eq(fmt("5 m^12"), "5 m^12", "m^12 still works");
  expect(fmt("5 m^13").find("out of range") != std::string::npos, "m^13 rejected");
  expect(fmt("5 m^0").find("out of range") != std::string::npos, "m^0 rejected");
}

void test_release_1108() {
  expect(fmt("9999-12-31 + 1 day").find("outside the calendar") != std::string::npos,
         "day past 9999-12-31 is rejected");
  expect(fmt("9999-12-31 + 1 month").find("outside the calendar") != std::string::npos,
         "month past 9999-12-31 is rejected");
  expect_eq(fmt("9999-12-31 + 0 day"), "Dec 31, 9999", "last calendar day stays");
  expect_eq(fmt("9999-12-30 + 1 day"), "Dec 31, 9999", "day before the end still works");
  expect(fmt("2026-01-01 + 1000000000000 days").find("outside the calendar") != std::string::npos,
         "trillion-day shift is rejected");
  expect(fmt("2026-01-01 + 9223372036854700000 days").find("outside the calendar") != std::string::npos,
         "near-LONG_MAX day shift is rejected");
  expect(fmt("2026-01-01 - 9223372036854700000 days").find("outside the calendar") != std::string::npos,
         "near-LONG_MIN day shift is rejected");
  expect_eq(fmt("2026-01-01 + 1 day"), "Jan 2, 2026", "ordinary day shift still works");
  expect(fmt("(1 m^2) ^ 1073741824").find("too large") != std::string::npos,
         "huge unit power is rejected");
  expect(fmt("(1 m^2) ^ 13").find("too large") != std::string::npos, "unit power 13 is rejected");
  expect_eq(fmt("(1 m^2) ^ 2"), "1 m^2^2", "unit power 2 still works");
  expect(lc::calendar_serial_ok(lc::days_from_civil(9999, 12, 31)), "max serial is in range");
  expect(lc::calendar_serial_ok(lc::days_from_civil(-9999, 1, 1)), "min serial is in range");
  expect(!lc::calendar_serial_ok(lc::days_from_civil(10000, 1, 1)), "year 10000 serial is out of range");
}

void test_rational_roots() {
  expect_eq(fmt("(8/27)^(1/3)"), "0.66666666666666666667…", "cube root display");
  expect(shown_eq(run("(8/27)^(1/3)").value, "2", "3"), "(8/27)^(1/3) is 2/3");
  expect(shown_eq(run("(-8/27)^(1/3)").value, "-2", "3"), "odd root of a negative");
  expect(shown_eq(run("(16/81)^(1/4)").value, "2", "3"), "fourth root");
  expect(fmt("(-16/81)^(1/4)").find("isn't real") != std::string::npos, "even root of a negative");
  expect_eq(fmt("8^(1/3)"), "2", "integer cube root");
  expect_eq(fmt("(-8)^(1/3)"), "-2", "negative integer cube root");
}

void test_irrational_trig() {
  lc::Options deg;
  deg.degrees = true;
  deg.digits = 20;
  expect_eq(fmt("sin(sqrt(2)*10^50)", deg), "-0.42566372593445880117", "sin sqrt2 1e50 deg");
  expect_eq(fmt("sin(sqrt(2)*10^40)", deg), "0.28767401414437307504", "sin sqrt2 1e40 deg");
  expect_eq(fmt("sin(sqrt(2)*10^30)", deg), "-0.93787729949836654094", "sin sqrt2 1e30 deg");
  expect_eq(fmt("sin(sqrt(2)*10^20)", deg), "0.64504263834459538388", "sin sqrt2 1e20 deg");
  lc::Options rad = deg;
  rad.degrees = false;
  expect(fmt("sin(2^300000)", rad).find("too large") != std::string::npos, "radian past the bit cap");
  expect_eq(fmt("sin(pi)", rad), "0", "sin pi still cancels");
}

void test_audit_fixes() {
  // H1: unit spellings are ordinary tape variables.
  {
    lc::Engine engine;
    lc::Options opt;
    lc::Tape tape;
    tape.add_line("bb = 2");
    tape.add_line("bb + 1");
    tape.recalculate(engine, opt);
    expect_eq(tape.lines[1].result.format(false, 20), "3", "bb+1 before edit");
    tape.set_line(0, "bb = 9");
    tape.recalculate_from(engine, opt, 0);
    expect_eq(tape.lines[0].result.format(false, 20), "9", "edited bb");
    expect_eq(tape.lines[1].result.format(false, 20), "10", "bb+1 follows live edit");
    expect(tape.last_eval_count == 2, "named edit reevaluates the dependent line");

    lc::Tape cycle;
    cycle.add_line("bb = cc");
    cycle.add_line("cc = bb");
    cycle.recalculate(engine, opt);
    expect(cycle.lines[0].in_cycle && cycle.lines[1].in_cycle, "bb/cc cycle detected");
    expect(cycle.lines[0].error.find("cycle") != std::string::npos, "bb/cc cycle error");
  }

  // L3: a name defined only later is not a forward dependency.
  {
    lc::Engine engine;
    lc::Options opt;
    lc::Tape tape;
    tape.add_line("y + 1");
    tape.add_line("y = 4");
    tape.recalculate(engine, opt);
    expect(tape.lines[0].error.find("Unknown name") != std::string::npos, "forward name stays unknown");
    expect_eq(tape.lines[1].result.format(false, 20), "4", "later definition still evaluates");
  }

  // M2: hex line survives serialize/deserialize, including bare FF.
  {
    lc::Engine engine;
    lc::Options opt;
    lc::Tape tape;
    tape.add_line("FF");
    tape.lines[0].input_base = 16;
    tape.lines[0].programmer = true;
    tape.add_line("FF = 1");
    tape.lines[1].input_base = 16;
    tape.lines[1].programmer = true;
    const std::string saved = tape.serialize();
    expect(saved.find("# lunduke-calculator tape 2") == 0, "mode tape uses format 2");
    expect(saved.find("#lc-mode 16 1") != std::string::npos, "hex mode is stored");
    expect(saved.find("FF = 1") != std::string::npos, "assignment target is not rewritten");
    lc::Tape loaded;
    loaded.deserialize(saved);
    expect(loaded.lines.size() == 2, "mode lines are not tape rows");
    expect(loaded.lines[0].input_base == 16 && loaded.lines[0].programmer, "hex mode restored");
    loaded.recalculate(engine, opt);
    expect(loaded.lines[0].error.empty(), "bare FF reloads in hex " + loaded.lines[0].error);
    expect_eq(loaded.lines[0].result.format(false, 20), "255", "FF is 255 after reload");

    lc::Tape legacy;
    legacy.deserialize("# lunduke-calculator tape 1\n1+1\n");
    legacy.recalculate(engine, opt);
    expect_eq(legacy.lines[0].result.format(false, 20), "2", "tape 1 still loads");
  }

  // M3: temperature intervals convert by scale only.
  expect_eq(fmt("(20 C - 10 C) in F"), "18 °F", "celsius interval in fahrenheit");
  expect_eq(fmt("20 C - 10 C in F"), "18 °F", "unparenthesized interval conversion");

  // M4: negative unit exponents.
  expect_eq(fmt("1 m^-1"), "1 m^-1", "m^-1");
  expect_eq(fmt("1 m^(-1)"), "1 m^-1", "m^(-1)");
  expect(fmt("1 m^-13").find("out of range") != std::string::npos, "m^-13 rejected");

  // M5: invalid UTF-8 is replaced before it can reach the tape.
  {
    lc::Tape tape;
    std::string raw = "# lunduke-calculator tape 1\n1+1\n";
    raw.push_back(static_cast<char>(0xFF));
    raw += "\n";
    tape.deserialize(raw);
    expect(tape.lines.size() == 2, "invalid byte line kept");
    expect(tape.lines[1].input.find('\xFF') == std::string::npos, "0xFF replaced");
    expect(tape.lines[1].input.find("\xEF\xBF\xBD") != std::string::npos, "replacement character");
  }

  // L1: glued // is not a comment.
  expect(fmt("8//2") != "8", "8//2 is not silently 8, got " + fmt("8//2"));
  expect_eq(fmt("8/2 // half"), "4", "spaced comment still works");

  // L2: invalid ISO month names the range.
  expect(fmt("2026-13-01").find("out of range") != std::string::npos, "month 13 message " + fmt("2026-13-01"));
  expect(fmt("2026-13-01").find("isn't a real date") == std::string::npos ||
             fmt("2026-13-01").find("Month 13") != std::string::npos,
         "month 13 does not start with a blank name");
}

void test_release_1106() {
  expect_eq(fmt("5 m / 2 in cm"), "250 cm", "divide then convert length");
  expect_eq(fmt("1 m / 2 in cm"), "50 cm", "metre quotient in centimetres");
  expect_eq(fmt("1 in in cm"), "2.54 cm", "inch conversion still uses inches");
  expect_eq(fmt("2 in"), "2 in", "bare inches stay inches");
  expect_eq(fmt("5 ft 11 in in cm"), "180.34 cm", "mixed feet still convert");
  expect(fmt("100 C / 2 in F").find("Can't divide a Celsius or Fahrenheit") != std::string::npos,
         "celsius divide is rejected after the conversion parse, got " + fmt("100 C / 2 in F"));

  expect(fmt("20 C * 2").find("Can't multiply a Celsius or Fahrenheit") != std::string::npos,
         "celsius multiply rejected");
  expect(fmt("100 C / 2").find("Can't divide a Celsius or Fahrenheit") != std::string::npos,
         "celsius divide rejected");
  expect(fmt("68 F * 2").find("Can't multiply a Celsius or Fahrenheit") != std::string::npos,
         "fahrenheit multiply rejected");
  expect_eq(fmt("100 K * 2"), "200 K", "kelvin scales");
  expect_eq(fmt("100 K / 2"), "50 K", "kelvin divides");
  expect_eq(fmt("(100 C - 20 C) * 2"), "160 °C", "celsius interval scales");
  expect_eq(fmt("(100 C - 20 C) / 2"), "40 °C", "celsius interval divides");

  expect(fmt("-300 C").find("absolute zero") != std::string::npos, "minus 300 C rejected");
  expect(fmt("-300 C in K").find("absolute zero") != std::string::npos, "minus 300 C in K rejected");
  expect(fmt("-1 K").find("absolute zero") != std::string::npos, "minus 1 K rejected");
  expect(fmt("-0.01 K").find("absolute zero") != std::string::npos, "minus 0.01 K rejected");
  expect_eq(fmt("20 C - 100 C"), "-80 °C", "negative celsius interval stays");
  expect_eq(fmt("-40 C in F"), "-40 °F", "minus 40 C stays valid");
  expect_eq(fmt("0 K"), "0 K", "absolute zero stays valid");

  expect(fmt("sin = 2").find("reserved") != std::string::npos, "sin assignment reserved");
  expect(fmt("phi = 2").find("reserved") != std::string::npos, "phi assignment reserved");
  expect(fmt("m = 10").find("reserved") != std::string::npos, "metre assignment reserved");
  expect(fmt("kg = 4").find("reserved") != std::string::npos, "kilogram assignment reserved");
  expect(fmt("pi = 3").find("reserved") != std::string::npos, "pi assignment still reserved");
  expect_eq(fmt("qty = 4"), "4", "ordinary name still assigns");

  const std::string huge = fmt("1e300");
  expect(huge.size() > 300 && huge.find('e') == std::string::npos, "tape keeps the exact 1e300 integer");
  expect_eq(lc::lcd_scientific_integer(huge, 12), "1e300", "lcd shows 1e300 in scientific form");
  const std::string pow400 = fmt("10^400");
  expect(pow400.size() > 400, "tape keeps the exact 10^400 integer");
  expect_eq(lc::lcd_scientific_integer(pow400, 12), "1e400", "lcd shows 10^400 in scientific form");
  expect(lc::lcd_is_wide_integer(huge), "1e300 is a wide integer");
  expect(!lc::lcd_is_wide_integer("1e300"), "scientific text is not a wide integer");

  const auto wrapped = lc::lcd_error_lines(
      "Unknown function 'CanThisBeAVeryLongUnknownFunctionNameThatMightClipOnTheLcd'", 24);
  expect(wrapped.size() == 2, "long lcd error uses two lines");
  expect(wrapped[0].size() <= 24 && wrapped[1].size() <= 24, "each lcd error line fits the glass");
  expect(lc::lcd_error_lines("Division by zero", 24).size() == 1, "short lcd error stays one line");
}

void test_deep_percent_chain() {
  std::string chain = "1";
  chain.append(400, '%');
  expect(fmt(chain).find("nested") != std::string::npos, "400 percents do not blow the stack");
  expect_eq(fmt("50%"), "50%", "a single percent still formats");
}

void test_cancel_nested_sin() {
  std::string expr = "1";
  for (int i = 0; i < 30; ++i) expr = "sin(" + expr + ")";
  lc::Options opt;
  opt.digits = 100000;
  opt.degrees = false;
  std::atomic<bool> cancel{false};
  std::atomic<std::int64_t> marked{0};
  opt.cancel = &cancel;
  lc::Engine engine;
  lc::Environment env;
  std::thread th([&] {
    std::this_thread::sleep_for(std::chrono::milliseconds(40));
    marked.store(std::chrono::duration_cast<std::chrono::microseconds>(
                     std::chrono::steady_clock::now().time_since_epoch())
                     .count());
    cancel.store(true);
  });
  lc::EvalOutput out = engine.evaluate(expr, env, opt);
  const auto done = std::chrono::duration_cast<std::chrono::microseconds>(
                        std::chrono::steady_clock::now().time_since_epoch())
                        .count();
  th.join();
  const double ms = marked.load() == 0 ? 1e9 : (done - marked.load()) / 1000.0;
  std::cout << "cancel_nested_sin_ms=" << ms << "\n";
  expect(out.cancelled, "nested sin at 100000 digits cancelled");
  expect(ms < 1000.0, "cancel latency under a second, ms=" + std::to_string(ms));
}

int main() {
  test_exact();
  test_units_and_dates();
  test_scientific();
  test_programmer();
  test_tape_and_nudge();
  test_qa_fixes();
  test_round3();
  test_preview_and_bindings();
  test_release_12_impl(g_passed, g_failed);
  test_lcd_font();
  test_lcd_align();
  test_display_rounding();
  test_large_trig();
  test_tape_keeps_entry_base();
  test_programmer_exact_store();
  test_shifts_outside_programmer();
  test_unit_exponent_range();
  test_release_1108();
  test_rational_roots();
  test_irrational_trig();
  test_cancel_nested_sin();
  test_audit_fixes();
  test_release_1106();
  test_audit_round();
  test_deep_percent_chain();
  test_round3_fixes();
  std::cout << g_passed << " passed, " << g_failed << " failed\n";
  return g_failed == 0 ? 0 : 1;
}

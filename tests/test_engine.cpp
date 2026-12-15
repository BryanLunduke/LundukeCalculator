// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 LCOS <lcos@lunduke.com>

#include "date.hpp"
#include "eval.hpp"
#include "lcdfont.hpp"
#include "pagelayout.hpp"
#include "parse.hpp"
#include "tape.hpp"

#include <chrono>
#include <cstdint>
#include <iostream>
#include <string>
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
  expect_eq(fmt("255+1", prog), "0", "8-bit wrap add");
  expect_eq(fmt("0xFF+1", prog), "0", "8-bit wrap hex");
  prog.word_signed = true;
  expect_eq(fmt("127+1", prog), "-128", "8-bit signed wrap");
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
  expect_eq(fmt("abs(-300 C)"), "300 °C", "abs deep cold");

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
  expect_eq(fmt("255.5+1", p8), "0", "truncate then wrap");
  expect_eq(fmt("1.9", p8), "1", "truncate toward zero");
  p8.word_signed = true;
  expect_eq(fmt("-1.9", p8), "-1", "truncate negative");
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
  const unsigned specials[] = {0x00B0, 0x2212, 0x00D7, 0x00F7, 0x2026};
  for (unsigned code : specials) {
    std::uint8_t rows[7] = {};
    int lit = 0;
    const bool ok = lc::lcd_glyph(code, rows);
    for (int i = 0; i < 7; ++i) lit += rows[i] != 0;
    expect(ok && lit > 0, "lcd special " + std::to_string(code));
  }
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

void test_display_rounding() {
  lc::Options two;
  two.digits = 2;
  expect_eq(fmt("0.996", two), "1.0", "0.996 at 2 digits");
  lc::Options twenty;
  twenty.digits = 20;
  expect_eq(fmt("999999999999999999995/100000000000000000000", twenty), "10.000000000000000000",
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
  test_display_rounding();
  test_large_trig();
  test_tape_keeps_entry_base();
  std::cout << g_passed << " passed, " << g_failed << " failed\n";
  return g_failed == 0 ? 0 : 1;
}

// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 LCOS <lcos@lunduke.com>

#include "date.hpp"
#include "eval.hpp"
#include "parse.hpp"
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
  expect_eq(fmt("20 C + 5 C"), "25 °C", "temp add");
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

int main() {
  test_exact();
  test_units_and_dates();
  test_scientific();
  test_programmer();
  test_tape_and_nudge();
  test_preview_and_bindings();
  std::cout << g_passed << " passed, " << g_failed << " failed\n";
  return g_failed == 0 ? 0 : 1;
}

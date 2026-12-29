// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 LCOS <lcos@lunduke.com>

#include "editops.hpp"
#include "eval.hpp"
#include "floatbits.hpp"
#include "parse.hpp"
#include "paste.hpp"
#include "suggest.hpp"
#include "tape.hpp"
#include "text.hpp"

#include <atomic>
#include <chrono>
#include <iostream>
#include <string>
#include <thread>

namespace {

int* g_passed = nullptr;
int* g_failed = nullptr;

void expect(bool cond, const std::string& msg) {
  if (!cond) {
    std::cerr << "FAIL " << msg << "\n";
    ++*g_failed;
  } else {
    ++*g_passed;
  }
}

void expect_eq(const std::string& got, const std::string& want, const std::string& msg) {
  if (got != want) {
    std::cerr << "FAIL " << msg << "\n  got  [" << got << "]\n  want [" << want << "]\n";
    ++*g_failed;
  } else {
    ++*g_passed;
  }
}

std::string fmt(const std::string& expr, const lc::Options& opt = lc::Options()) {
  lc::Engine engine;
  lc::Environment env;
  lc::EvalOutput out = engine.evaluate(expr, env, opt);
  if (!out.value.ok()) return "ERR:" + out.value.error();
  return out.value.format(opt.fraction, opt.digits);
}

bool starts(const std::string& got, const std::string& prefix) {
  return got.size() >= prefix.size() && got.compare(0, prefix.size(), prefix) == 0;
}

void test_phrases() {
  expect_eq(fmt("20% off 80"), "64", "20% off 80");
  expect_eq(fmt("80 + 20%"), "96", "80 + 20% still works");
  expect_eq(fmt("15 is what % of 60"), "25%", "15 is what % of 60");
  expect_eq(fmt("15 is what % of 0"), "ERR:Division by zero", "15 is what % of 0");
  expect_eq(fmt("what % of 60 is 15"), "25%", "what % of 60 is 15");
  expect_eq(fmt("20% of what is 15"), "75", "20% of what is 15");
  expect_eq(fmt("tip 18% on 64.20"), "11.556", "tip amount");
  expect_eq(fmt("tip 18% on 64.20 split 3"), "25.252", "tip split three ways of the total");
  expect_eq(fmt("64.20 split 3"), "21.4", "split a bill");
  expect_eq(fmt("increase 50 by 10%"), "55", "increase by percent");
  expect_eq(fmt("decrease 50 by 10%"), "45", "decrease by percent");
  expect_eq(fmt("% change from 50 to 60"), "20%", "percent change");
  expect_eq(fmt("20% off 80 // sale"), "64", "phrase with a trailing comment");
}

void test_new_units() {
  expect_eq(fmt("8 bit/s in B/s"), "1 B/s", "bits per second to bytes");
  expect_eq(fmt("1000 kbit/s in Mbps"), "1 Mbit/s", "kbit/s to Mbit/s");
  expect_eq(fmt("1 KiB/s in B/s"), "1024 B/s", "KiB/s compound");
  expect(starts(fmt("8 Mbps in MB/s"), "1 "), "megabits to megabytes " + fmt("8 Mbps in MB/s"));
  expect(starts(fmt("30 mpg in L/100km"), "7.84"), "30 mpg US is about 7.84 L/100km, got " + fmt("30 mpg in L/100km"));
  expect(starts(fmt("8 L/100km in mpg"), "29.4"), "8 L/100km back to mpg, got " + fmt("8 L/100km in mpg"));
  const std::string uk = fmt("30 ukmpg in L/100km");
  expect(starts(uk, "9.41"), "UK gallon is larger, so 30 ukmpg uses more fuel, got " + uk);
  expect(fmt("30 mpg in ukmpg").find("mpg UK") != std::string::npos, "mpg to UK mpg keeps the unit");
  expect_eq(fmt("1 cup flour in g"), "120 g", "cup of flour");
  expect_eq(fmt("cup sugar in g"), "200 g", "bare cup of sugar");
  expect_eq(fmt("2 tbsp butter in g"), "28.375 g", "tablespoons of butter");
  expect(starts(fmt("1 cup water in g"), "236.588"), "cup of water " + fmt("1 cup water in g"));
  expect_eq(fmt("1 mcup in ml"), "250 mL", "metric cup");
  expect_eq(fmt("1 pint in cup"), "2 cup", "pint is two cups");
  expect_eq(fmt("4 fl oz in cup"), "0.5 cup", "fluid ounces");
  expect_eq(fmt("1 in in px"), "96 px", "inch at 96 dpi");
  expect(starts(fmt("1 pt in px"), "1.3333333333333333333"), "point to pixels " + fmt("1 pt in px"));
  expect_eq(fmt("1 em in px"), "16 px", "em is 16 px by default");
  expect_eq(fmt("6 pc in in"), "1 in", "six picas are an inch");
  lc::Options dpi;
  dpi.typography_dpi = 72;
  dpi.em_pixels = 12;
  expect_eq(fmt("1 in in px", dpi), "72 px", "configurable dpi");
  expect_eq(fmt("1 em in px", dpi), "12 px", "configurable em");
}

void test_notebook_tape() {
  lc::Engine engine;
  lc::Options opt;
  lc::Tape tape;
  tape.add_line("# Groceries");
  tape.add_line("2");
  tape.add_line("3 // produce");
  tape.add_line("// skip me");
  tape.add_line("sum above");
  tape.add_line("");
  tape.add_line("10");
  tape.add_line("average above");
  tape.add_line("# Other");
  tape.add_line("4");
  tape.add_line("total");
  tape.recalculate(engine, opt);
  expect(tape.lines[0].kind == lc::LineKind::Heading, "heading kind");
  expect(tape.lines[0].error.empty(), "heading is not an error");
  expect_eq(tape.lines[1].result.format(false, 20), "2", "grocery line");
  expect_eq(tape.lines[2].result.format(false, 20), "3", "trailing comment still evaluates");
  expect(tape.lines[3].kind == lc::LineKind::Comment, "full-line comment");
  expect_eq(tape.lines[4].result.format(false, 20), "5", "sum above ignores the comment");
  expect(tape.lines[5].kind == lc::LineKind::Blank, "blank separator");
  expect_eq(tape.lines[7].result.format(false, 20), "10", "average after a blank sees only 10");
  expect_eq(tape.lines[10].result.format(false, 20), "4", "total is scoped to the heading");

  tape.add_line("alpha = beta");
  tape.add_line("beta = alpha");
  tape.recalculate(engine, opt);
  expect(tape.lines[11].error.find("cycle") != std::string::npos, "forward cycle " + tape.lines[11].error);
  expect(tape.lines[12].error.find("cycle") != std::string::npos, "backward cycle");

  lc::Tape self;
  self.add_line("alpha = alpha + 1");
  self.recalculate(engine, opt);
  expect(self.lines[0].error.find("cycle") != std::string::npos, "self cycle");

  const std::string saved = tape.serialize();
  lc::Tape loaded;
  loaded.deserialize(saved);
  loaded.recalculate(engine, opt);
  expect(loaded.lines.size() == tape.lines.size(), "headings round-trip");
  expect(loaded.lines[0].input[0] == '#', "heading text kept");
  expect_eq(loaded.lines[4].result.format(false, 20), "5", "reloaded sum");

  lc::Tape legacy;
  legacy.deserialize("# lunduke-calculator tape 1\nrent = 1450\nrent * 12\n");
  legacy.recalculate(engine, opt);
  expect(legacy.lines.size() == 2, "old magic line is not a heading");
  expect_eq(legacy.lines[1].result.format(false, 20), "17400", "old tape still calculates");
}

void test_dependencies() {
  lc::Engine engine;
  lc::Options opt;
  lc::Tape tape;
  tape.add_line("rent = 1450");
  tape.add_line("rent * 12");
  tape.add_line("1 + 1");
  tape.recalculate(engine, opt);
  tape.set_line(0, "rent = 1500");
  tape.recalculate_from(engine, opt, 0);
  expect_eq(tape.lines[0].result.format(false, 20), "1500", "edited name");
  expect_eq(tape.lines[1].result.format(false, 20), "18000", "dependent followed");
  expect_eq(tape.lines[2].result.format(false, 20), "2", "independent line kept");
  expect(tape.last_eval_count == 2, "only the name and its user, count " + std::to_string(tape.last_eval_count));

  lc::Tape wide;
  for (int i = 0; i < 10000; ++i) wide.add_line(std::to_string(i + 1));
  wide.recalculate(engine, opt);
  expect_eq(wide.lines[9999].result.format(false, 20), "10000", "last independent line");
  wide.set_line(0, "7");
  const auto t0 = std::chrono::steady_clock::now();
  wide.recalculate_from(engine, opt, 0);
  const auto ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
  std::cout << "recalc_10k_ms=" << ms << " evals=" << wide.last_eval_count << "\n";
  expect(wide.last_eval_count == 1, "one line of ten thousand was evaluated");
#ifdef __SANITIZE_ADDRESS__
  const double limit = 400.0;
#else
  const double limit = 50.0;
#endif
  expect(ms < limit, "editing line 1 of 10000 is near-instant, ms=" + std::to_string(ms));
  expect_eq(wide.lines[0].result.format(false, 20), "7", "edited first line");
  expect_eq(wide.lines[1].result.format(false, 20), "2", "second line was not recomputed into something else");
  expect_eq(wide.lines[9999].result.format(false, 20), "10000", "tail stayed put");
}

void test_suggest_paste_bits() {
  lc::Engine engine;
  lc::Environment env;
  lc::Options opt;
  lc::EvalOutput miss = engine.evaluate("5 metr", env, opt);
  expect(!miss.value.ok(), "metr is not a unit");
  expect(miss.error_begin >= 0 && miss.error_end > miss.error_begin, "error span is set");
  expect_eq(miss.suggestion, "meter", "did you mean meter, got " + miss.suggestion);
  lc::EvalOutput fn = engine.evaluate("sqr(4)", env, opt);
  expect_eq(fn.suggestion, "sqrt", "did you mean sqrt, got " + fn.suggestion);

  lc::SmartPaste money = lc::interpret_paste("$1,234.56");
  expect(money.single, "dollar amount is rewritten");
  expect_eq(money.text, "1234.56", "grouped dollars");
  lc::SmartPaste euro = lc::interpret_paste("1.234,56 EUR");
  expect_eq(euro.text, "1234.56", "European grouping");
  lc::SmartPaste thousands = lc::interpret_paste("1,234");
  expect(thousands.single, "a lone 1,234 is thousands grouping");
  expect_eq(thousands.text, "1234", "1,234 strips the thousands comma");
  lc::SmartPaste grouped = lc::interpret_paste("12,345.67");
  expect(grouped.single, "12,345.67 is grouped thousands with a decimal");
  expect_eq(grouped.text, "12345.67", "12,345.67 drops the thousands comma");
  lc::SmartPaste millions = lc::interpret_paste("1,234,567");
  expect(millions.single, "1,234,567 is thousands grouping");
  expect_eq(millions.text, "1234567", "1,234,567 drops grouping commas");
  lc::SmartPaste euro_decimal = lc::interpret_paste("1,23");
  expect(euro_decimal.single, "1,23 stays a decimal rewrite");
  expect_eq(euro_decimal.text, "1.23", "two-digit comma is a decimal mark");
  lc::SmartPaste max_call = lc::interpret_paste("max(1,234)");
  expect(!max_call.single && !max_call.column, "max(1,234) is not rewritten");
  lc::SmartPaste gcd_call = lc::interpret_paste("gcd(12,345)");
  expect(!gcd_call.single && !gcd_call.column, "gcd(12,345) is not rewritten");
  lc::SmartPaste hinted = lc::interpret_paste("$1,234");
  expect_eq(hinted.text, "1234", "currency makes 1,234 thousands");
  lc::SmartPaste col = lc::interpret_paste("1.25\n2.50\n3\n");
  expect(col.column && col.numbers.size() == 3, "column of numbers");
  expect_eq(fmt(col.numbers[0] + "+" + col.numbers[1] + "+" + col.numbers[2]), "6.75", "column sum");
  lc::SmartPaste plain = lc::interpret_paste("42");
  expect(!plain.single && !plain.column, "plain 42 is ordinary paste text");
  lc::SmartPaste expr = lc::interpret_paste("2+3");
  expect(!expr.single && !expr.column, "plain 2+3 is ordinary paste text");
  lc::SmartPaste times = lc::interpret_paste("2×3");
  expect(!times.single && !times.column, "plain 2×3 is ordinary paste text");
  lc::SmartPaste pi = lc::interpret_paste("π");
  expect(!pi.single && !pi.column, "plain π is ordinary paste text");
  lc::SmartPaste exprs = lc::interpret_paste("2+3\n4+5");
  expect(!exprs.column && !exprs.single, "multiline expressions are not a number column");
  lc::SmartPaste signed_col = lc::interpret_paste("-1\n2\n+3");
  expect(signed_col.column && signed_col.numbers.size() == 3, "signed number column");
  lc::SmartPaste money_nl = lc::interpret_paste("$1,234.56\n");
  expect(money_nl.single, "currency paste still rewrites after a trailing newline");
  expect_eq(money_nl.text, "1234.56", "currency paste text after newline");
  lc::SmartPaste nbsp = lc::interpret_paste("1\xC2\xA0" "234");
  expect(nbsp.single, "NBSP thousands grouping is rewritten");
  expect_eq(nbsp.text, "1234", "1 NBSP 234 becomes 1234");
  lc::SmartPaste nbsp_space = lc::interpret_paste("1 234");
  expect_eq(nbsp_space.text, "1234", "ASCII space grouping still becomes 1234");
  expect_eq(lc::fold_paste_padding(std::string("\xC2\xA0") + "42" + "\xC2\xA0"), "42",
            "NBSP-padded 42 folds to 42");
  expect_eq(lc::fold_paste_padding(std::string("\xE2\x80\x89") + "42" + "\xE2\x80\xAF"), "42",
            "thin space and narrow NBSP fold to 42");
  expect_eq(lc::strip_utf8_bom(std::string("\xEF\xBB\xBF") + "42"), "42", "UTF-8 BOM is stripped from 42");

  expect(lc::power_needs_wrap("-3"), "leading unary minus needs wrap");
  expect(lc::power_needs_wrap("2+3"), "sum needs wrap");
  expect(!lc::power_needs_wrap("3"), "plain 3 does not need wrap");
  expect(!lc::power_needs_wrap("(-3)"), "already wrapped -3 does not need wrap");
  expect(lc::incomplete_operand(""), "empty entry is incomplete");
  expect(lc::incomplete_operand("2+"), "trailing plus is incomplete");
  expect(lc::incomplete_operand("2-"), "trailing minus is incomplete");
  expect(lc::incomplete_operand("15 AND "), "trailing AND is incomplete");
  expect(!lc::incomplete_operand("2+3"), "finished sum is a complete operand");
  expect(!lc::incomplete_operand("-3"), "unary minus number is a complete operand");
  expect_eq(lc::continue_operator_text(" AND "), "AND ", "AND continuation keeps a trailing space");
  expect_eq(lc::continue_operator_text(" mod "), "mod ", "MOD continuation keeps a trailing space");
  expect_eq(lc::continue_operator_text("<<"), "<<", "shift continuation");
  expect(lc::ans_operator_prefix("A"), "HEX A is still an AND prefix");
  expect(lc::ans_operator_prefix("AN"), "AN is an AND prefix");
  expect(!lc::ans_operator_prefix("A5"), "HEX A5 is not an operator prefix");
  expect(!lc::ans_operator_prefix("ans"), "ans is not an AND prefix");
  expect(!lc::ans_operator_prefix("si"), "sin is not a shift prefix");
  expect_eq(lc::complete_ans_operator("AND"), "ans AND ", "typed AND continues from ans");
  expect_eq(lc::complete_ans_operator("<<"), "ans <<", "typed << continues from ans");
  expect_eq(lc::complete_ans_operator("mod"), "ans mod ", "typed mod continues from ans");
  expect_eq(lc::complete_ans_operator("NOT"), "NOT ans", "typed NOT applies to ans");
  expect_eq(lc::complete_ans_operator("!"), "ans!", "typed ! applies to ans");
  expect(lc::complete_ans_operator("A").empty(), "HEX A does not complete an operator");
  expect(lc::complete_typed_ans_operator("NOT").empty(), "keyboard NOT does not insert ans");
  expect_eq(lc::complete_typed_ans_operator("AND"), "ans AND ", "keyboard AND still continues from ans");
  expect(lc::incomplete_operand("1+"), "1+ is incomplete so a bit click can ignore it");

  const lc::IeeeView one = lc::decode_ieee(0x3f800000ULL, 32);
  expect_eq(one.exact, "1", "float32 one");
  expect(one.sign == 0 && one.exponent == 127 && one.mantissa == 0, "float32 fields of 1");
  const lc::Value half = lc::Value::rational(lc::q_make(3, 2));
  const lc::IeeeView half32 = lc::decode_ieee(lc::ieee_bits_from_value(half, 32), 32);
  expect_eq(half32.exact, "1.5", "float32 inspects rational 1.5");
  expect(half32.kind == "normal" && half32.exponent == 127 && half32.mantissa == 0x400000ULL,
         "float32 1.5 fields");
  expect(lc::ieee_bits_from_value(half, 32) == 0x3FC00000ULL, "float32 bits of 1.5");
  const lc::IeeeView half64 = lc::decode_ieee(lc::ieee_bits_from_value(half, 64), 64);
  expect_eq(half64.exact, "1.5", "float64 inspects rational 1.5");
  expect(half64.kind == "normal" && half64.exponent == 1023 && half64.mantissa == 0x8000000000000ULL,
         "float64 1.5 fields");
  expect(lc::ieee_bits_from_value(half, 64) == 0x3FF8000000000000ULL, "float64 bits of 1.5");
  const lc::Value word255 = lc::Value::rational(255);
  expect(lc::ieee_bits_from_value(word255, 32) == 255, "integer 255 keeps raw word bits");
  expect(lc::ieee_bits_from_value(lc::Value::rational(0), 32) == 0, "integer 0 stays zero bits");
  const lc::IeeeView tenth = lc::decode_ieee(0x3dcccccdULL, 32);
  expect_eq(tenth.exact, "0.100000001490116119384765625", "exact float32 0.1");
  auto rational_bits = [](long num, long den, int width) {
    return lc::ieee_bits_from_value(lc::Value::rational(lc::q_make(num, den)), width);
  };
  expect(rational_bits(1, 10, 64) == 0x3FB999999999999AULL, "float64 bits of 0.1 round to nearest");
  expect(rational_bits(1, 5, 64) == 0x3FC999999999999AULL, "float64 bits of 0.2 round to nearest");
  expect(rational_bits(2, 5, 64) == 0x3FD999999999999AULL, "float64 bits of 0.4 round to nearest");
  expect(rational_bits(4, 5, 64) == 0x3FE999999999999AULL, "float64 bits of 0.8 round to nearest");
  expect(rational_bits(9, 10, 64) == 0x3FECCCCCCCCCCCCDULL, "float64 bits of 0.9 round to nearest");
  expect(rational_bits(11, 10, 64) == 0x3FF199999999999AULL, "float64 bits of 1.1 round to nearest");
  expect(rational_bits(1, 100, 64) == 0x3F847AE147AE147BULL, "float64 bits of 0.01 round to nearest");
  expect(rational_bits(-1, 10, 64) == 0xBFB999999999999AULL, "float64 bits of -0.1 round to nearest");
  expect(rational_bits(1, 10, 32) == 0x3DCCCCCDULL, "float32 bits of 0.1 round to nearest");
  const lc::IeeeView tenth64 = lc::decode_ieee(rational_bits(1, 10, 64), 64);
  expect(tenth64.mantissa == 0x999999999999AULL, "float64 0.1 mantissa is 0x999999999999A");
  expect(tenth64.exact.find("0.10000000000000000555") == 0, "float64 0.1 exact decimal");
  expect(lc::encode_ieee(one.sign, one.exponent, one.mantissa, 32) == 0x3f800000ULL, "encode round-trip");
  const lc::IeeeView neg = lc::decode_ieee(lc::ieee_from_float_bits(-2.0f), 32);
  expect_eq(neg.exact, "-2", "float32 -2");
  expect_eq(neg.kind, "normal", "normal kind");

  mpz_class word = 0;
  word = lc::insert_field(word, 0, 7, mpz_class(0xAB), 32);
  word = lc::insert_field(word, 8, 15, mpz_class(0x0C), 32);
  expect(lc::extract_field(word, 0, 7) == 0xAB, "low byte field");
  expect(lc::extract_field(word, 8, 15) == 0x0C, "next byte field");

  std::uint32_t cp = 0;
  expect(lc::parse_codepoint("U+00A3", cp) && cp == 0xA3, "code point lookup");
  expect_eq(lc::utf8_from_codepoint(0xA3), "\xC2\xA3", "utf-8 pound");
  expect(std::string(lc::ascii_name(10)) == "LF", "line feed name");

  expect_eq(lc::group_digits("17400"), "17,400", "group an integer");
  expect_eq(lc::group_digits("-1234.5 cm"), "-1,234.5 cm", "group a signed quantity");
  expect_eq(lc::group_digits("1/2"), "1/2", "leave a fraction");
  expect_eq(lc::group_digits("6h 15m"), "6h 15m", "leave a duration");
}

void test_cancel() {
  std::atomic<bool> stop{true};
  lc::Options opt;
  opt.cancel = &stop;
  {
    lc::Engine engine;
    lc::Environment env;
    lc::EvalOutput early = engine.evaluate("10000!", env, opt);
    expect(early.cancelled, "pre-set cancel stops 10000! immediately, err=" + early.value.error());
  }
  stop = false;
  std::atomic<bool> finished{false};
  lc::EvalOutput out;
  std::thread worker([&] {
    lc::Engine engine;
    lc::Environment env;
    out = engine.evaluate("10000!", env, opt);
    finished = true;
  });
  stop = true;
  worker.join();
  expect(finished.load(), "cancelled factorial returned");
  expect(out.cancelled || (out.value.error().find("Cancelled") != std::string::npos),
         "factorial noticed the cancel flag");
}

}  // namespace

void test_round6() {
  expect_eq(fmt("α"), "ERR:Unknown character 'α'", "unknown alpha keeps the UTF-8 character");
  expect_eq(fmt("€"), "ERR:Unknown character '€'", "unknown euro keeps the UTF-8 character");
  std::string bad = "1+";
  bad.push_back(static_cast<char>(0xFF));
  expect_eq(fmt(bad), "ERR:Unknown byte 0xFF", "invalid UTF-8 is reported as a hex byte");
  expect_eq(lc::sanitize_utf8(std::string("a") + static_cast<char>(0xFF) + "b"), "a\xEF\xBF\xBD" "b",
            "sanitize replaces an invalid byte");
  lc::Tape tape;
  tape.deserialize(std::string("# lunduke-calculator tape 1\n") + static_cast<char>(0xFF) + "2+2\n");
  expect(!tape.lines.empty(), "invalid UTF-8 tape still loads");
  expect(tape.lines.front().input.find('\xFF') == std::string::npos, "loaded tape drops raw invalid bytes");
  lc::ParseOutput parsed = lc::parse_expression("α");
  expect(!parsed.ok(), "alpha does not parse");
  expect_eq(parsed.error, "Unknown character 'α'", "parse error names alpha");
}

void test_round7() {
  lc::SmartPaste thin = lc::interpret_paste("1\xE2\x80\x89" "234");
  expect(thin.single, "thin space thousands grouping is rewritten");
  expect_eq(thin.text, "1234", "1 thin-space 234 becomes 1234");
  lc::SmartPaste narrow = lc::interpret_paste("1\xE2\x80\xAF" "234");
  expect(narrow.single, "narrow NBSP thousands grouping is rewritten");
  expect_eq(narrow.text, "1234", "1 narrow-NBSP 234 becomes 1234");

  std::string nul = "2+2";
  nul.push_back('\0');
  nul += "+9";
  expect_eq(lc::sanitize_utf8(nul), "2+2\xEF\xBF\xBD+9", "sanitize replaces a NUL byte");
  expect_eq(lc::unknown_input_message(std::string(1, '\0'), 0), "Unknown character '\xEF\xBF\xBD'",
            "NUL error text stays a complete C string");

  lc::Engine engine;
  lc::Environment env;
  lc::Options opt;
  lc::Tape bom;
  bom.deserialize(std::string("\xEF\xBB\xBF") + "# lunduke-calculator tape 1\n2+2\n3+3\n");
  expect(bom.lines.size() == 2, "BOM tape header is not kept as a line");
  expect_eq(bom.lines[0].input, "2+2", "BOM tape first expression");
  bom.recalculate(engine, opt);
  expect(bom.lines[0].error.empty() && bom.lines[1].error.empty(), "BOM tape evaluates cleanly");
  expect_eq(bom.lines[0].result.format(false, 12), "4", "BOM tape 2+2");
  expect_eq(bom.lines[1].result.format(false, 12), "6", "BOM tape 3+3");
  expect(bom.serialize().find("# lunduke-calculator tape 1") == 0, "BOM tape serializes one header");
  expect(bom.serialize().find("# lunduke-calculator tape 1", 1) == std::string::npos,
         "BOM tape does not duplicate the header");

  lc::Tape plain;
  plain.deserialize(std::string("\xEF\xBB\xBF") + "2+2\n");
  expect(plain.lines.size() == 1, "BOM plain-text file loads one line");
  expect_eq(plain.lines[0].input, "2+2", "BOM is stripped from a plain expression file");
  plain.recalculate(engine, opt);
  expect(plain.lines[0].error.empty(), "BOM plain expression evaluates");

  lc::Tape nultape;
  std::string raw = "# lunduke-calculator tape 1\n2+2";
  raw.push_back('\0');
  raw += "+9\n";
  nultape.deserialize(raw);
  expect(nultape.lines.size() == 1, "NUL tape keeps one expression line");
  expect(nultape.lines[0].input.find('\0') == std::string::npos, "loaded tape drops the raw NUL");
  expect(nultape.lines[0].input.find("\xEF\xBF\xBD") != std::string::npos, "NUL becomes the replacement character");
  expect_eq(nultape.lines[0].input, "2+2\xEF\xBF\xBD+9", "NUL tape line stays complete");
  nultape.recalculate(engine, opt);
  expect(!nultape.lines[0].error.empty(), "NUL tape line reports an error");
  expect(nultape.lines[0].error.find('\0') == std::string::npos, "NUL error text is not truncated");
  expect(nultape.lines[0].error.find("Unknown character") != std::string::npos, "NUL error names the character");
}

void test_release_12_impl(int& passed, int& failed) {
  g_passed = &passed;
  g_failed = &failed;
  test_phrases();
  test_new_units();
  test_notebook_tape();
  test_dependencies();
  test_suggest_paste_bits();
  test_cancel();
  test_round6();
  test_round7();
}

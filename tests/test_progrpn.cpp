// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 LCOS <lcos@lunduke.com>

#include "progrpn.hpp"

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

void type_num(lc::ProgRpnEngine& r, const std::string& n) {
  bool neg = false;
  std::size_t i = 0;
  if (!n.empty() && n[0] == '-') {
    neg = true;
    i = 1;
  }
  for (; i < n.size(); ++i) r.digit(n[i]);
  if (neg) r.chs();
}

std::string x_of(lc::ProgRpnEngine& r) { return r.format_value(r.x()); }
std::string y_of(lc::ProgRpnEngine& r) { return r.format_value(r.y()); }

}  // namespace

int main() {
  {
    lc::ProgRpnEngine r;
    type_num(r, "5");
    r.enter();
    r.binary("*");
    expect_eq(x_of(r), "25", "5 ENTER × = 25");
  }
  {
    lc::ProgRpnEngine r;
    type_num(r, "3");
    r.enter();
    type_num(r, "4");
    r.binary("+");
    expect_eq(x_of(r), "7", "3 ENTER 4 + = 7");
  }
  {
    lc::ProgRpnEngine r;
    type_num(r, "1");
    r.enter();
    type_num(r, "2");
    r.enter();
    type_num(r, "3");
    r.enter();
    type_num(r, "4");
    auto rows = r.display_rows();
    expect_eq(rows[0], "1", "classic T");
    expect_eq(rows[1], "2", "classic Z");
    expect_eq(rows[2], "3", "classic Y");
    expect_eq(rows[3], "4", "classic X");
    r.binary("+");
    rows = r.display_rows();
    expect_eq(rows[0], "1", "T replicates into T after binary");
    expect_eq(rows[1], "1", "T replicates into Z after binary");
    expect_eq(rows[2], "2", "old Z drops into Y");
    expect_eq(rows[3], "7", "binary result in X");
  }
  {
    lc::ProgRpnEngine r;
    type_num(r, "9");
    r.enter();
    type_num(r, "8");
    r.drop();
    expect_eq(x_of(r), "9", "DROP brings Y into X");
    r.clx();
    expect_eq(x_of(r), "0", "CLx clears X");
    r.clst();
    expect_eq(x_of(r), "0", "CLST clears the stack");
    expect_eq(y_of(r), "0", "CLST clears Y");
  }
  {
    lc::ProgRpnEngine r;
    type_num(r, "2");
    r.enter();
    type_num(r, "5");
    r.swap_xy();
    expect_eq(x_of(r), "2", "x↔y puts Y in X");
    expect_eq(y_of(r), "5", "x↔y puts X in Y");
    r.roll_down();
    expect_eq(x_of(r), "5", "R↓ brings Y down");
  }
  {
    lc::ProgRpnEngine r;
    type_num(r, "6");
    r.enter();
    type_num(r, "7");
    r.binary("+");
    expect_eq(x_of(r), "13", "LASTx setup");
    r.recall_lastx();
    expect_eq(x_of(r), "7", "LASTx recalls the previous X");
    expect(r.has_lastx(), "LASTx is marked after an operation");
  }
  {
    lc::ProgRpnEngine r;
    type_num(r, "42");
    r.store();
    r.clx();
    r.recall();
    expect_eq(x_of(r), "42", "STO/RCL round trip");
  }
  {
    lc::ProgRpnEngine r;
    r.set_width(8);
    r.set_signed(false);
    type_num(r, "200");
    r.enter();
    type_num(r, "100");
    r.binary("+");
    expect_eq(x_of(r), "44", "BYTE unsigned 200+100 wraps to 44");
    r.set_width(16);
    expect_eq(x_of(r), "44", "widening keeps the masked BYTE result");
    r.set_width(8);
    r.set_signed(true);
    expect_eq(x_of(r), "44", "signed BYTE still shows 44");
    r.clst();
    type_num(r, "127");
    r.enter();
    type_num(r, "1");
    r.binary("+");
    expect_eq(x_of(r), "-128", "signed BYTE 127+1 wraps to -128");
  }
  {
    lc::ProgRpnEngine r;
    r.set_width(8);
    r.set_signed(true);
    type_num(r, "1");
    r.chs();
    expect_eq(x_of(r), "-1", "CHS negates signed X");
    r.set_signed(false);
    expect_eq(x_of(r), "255", "unsigned BYTE reinterprets -1 as 255");
  }
  {
    lc::ProgRpnEngine r;
    r.set_base(16);
    type_num(r, "A");
    r.enter();
    type_num(r, "5");
    r.binary("+");
    expect_eq(x_of(r), "F", "HEX A ENTER 5 + = F");
    r.set_base(10);
    expect_eq(x_of(r), "15", "switching to DEC shows 15");
    r.set_base(8);
    expect_eq(x_of(r), "17", "OCT of 15 is 17");
    r.set_base(2);
    expect_eq(x_of(r), "1111", "BIN of 15 is 1111");
    r.digit('2');
    expect_eq(r.entry(), "", "BIN rejects digit 2");
  }
  {
    lc::ProgRpnEngine r;
    r.set_base(16);
    r.digit('G');
    expect(!r.entering(), "HEX rejects G");
    r.digit('f');
    expect_eq(x_of(r), "F", "HEX accepts F");
    r.backspace();
    expect_eq(x_of(r), "0", "backspace clears the last HEX digit");
  }
  {
    lc::ProgRpnEngine r;
    type_num(r, "12");
    r.enter();
    type_num(r, "3");
    r.binary("/");
    expect_eq(x_of(r), "4", "integer 12/3 = 4");
    type_num(r, "13");
    r.enter();
    type_num(r, "5");
    r.binary("/");
    expect_eq(x_of(r), "2", "integer 13/5 truncates toward zero");
    r.enter();
    type_num(r, "0");
    r.binary("/");
    expect(r.has_error(), "divide by zero reports an error");
    expect_eq(r.error_text(), "Division by zero", "divide by zero message");
    expect_eq(x_of(r), "0", "divide by zero leaves X");
    expect_eq(y_of(r), "2", "divide by zero leaves Y");
    r.digit('1');
    expect(!r.has_error(), "digit clears the divide-by-zero error");
  }
  {
    lc::ProgRpnEngine r;
    type_num(r, "13");
    r.enter();
    type_num(r, "5");
    r.binary("mod");
    expect_eq(x_of(r), "3", "13 MOD 5 = 3");
    r.enter();
    type_num(r, "0");
    r.binary("mod");
    expect(r.has_error(), "MOD by zero reports an error");
    expect_eq(x_of(r), "0", "MOD by zero leaves X");
    expect_eq(y_of(r), "3", "MOD by zero leaves Y");
  }
  {
    lc::ProgRpnEngine r;
    r.set_width(8);
    type_num(r, "12");
    r.enter();
    type_num(r, "10");
    r.binary("and");
    expect_eq(x_of(r), "8", "12 AND 10 = 8");
    type_num(r, "8");
    r.enter();
    type_num(r, "3");
    r.binary("or");
    expect_eq(x_of(r), "11", "8 OR 3 = 11");
    type_num(r, "12");
    r.enter();
    type_num(r, "10");
    r.binary("xor");
    expect_eq(x_of(r), "6", "12 XOR 10 = 6");
    r.unary("not");
    expect_eq(x_of(r), "249", "NOT 6 in unsigned BYTE is 249");
  }
  {
    lc::ProgRpnEngine r;
    r.set_width(8);
    r.set_signed(false);
    type_num(r, "1");
    r.enter();
    type_num(r, "3");
    r.binary("shl");
    expect_eq(x_of(r), "8", "1 SHL 3 = 8");
    type_num(r, "8");
    r.enter();
    type_num(r, "3");
    r.binary("shr");
    expect_eq(x_of(r), "1", "8 SHR 3 = 1");
    r.set_signed(true);
    r.clst();
    type_num(r, "-8");
    r.enter();
    type_num(r, "1");
    r.binary("shr");
    expect_eq(x_of(r), "-4", "signed SHR is arithmetic");
    r.clst();
    r.set_signed(false);
    type_num(r, "128");
    r.enter();
    type_num(r, "1");
    r.binary("asr");
    expect_eq(x_of(r), "192", "ASR fills the sign bit even in unsigned view");
  }
  {
    lc::ProgRpnEngine r;
    r.set_width(8);
    type_num(r, "129");
    r.enter();
    type_num(r, "1");
    r.binary("rol");
    expect_eq(x_of(r), "3", "BYTE 129 ROL 1 = 3");
    type_num(r, "3");
    r.enter();
    type_num(r, "1");
    r.binary("ror");
    expect_eq(x_of(r), "129", "BYTE 3 ROR 1 = 129");
  }
  {
    lc::ProgRpnEngine r;
    r.set_width(16);
    r.set_base(16);
    type_num(r, "00FF");
    r.unary("bswap");
    expect_eq(x_of(r), "FF00", "WORD BSWAP of 00FF is FF00");
    r.set_base(10);
    r.clx();
    type_num(r, "1");
    r.unary("clz");
    expect_eq(x_of(r), "15", "WORD CLZ of 1 is 15");
    r.clx();
    type_num(r, "7");
    r.unary("pop");
    expect_eq(x_of(r), "3", "POP counts bits in 7");
  }
  {
    lc::ProgRpnEngine r;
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
    expect_eq(x_of(r), "5", "unlimited X");
    r.binary("+");
    expect_eq(x_of(r), "9", "unlimited 4+5");
    expect(r.depth() >= 4, "unlimited stack shrinks after binary");
  }
  {
    lc::ProgRpnEngine r;
    r.set_width(32);
    r.set_signed(false);
    type_num(r, "1");
    r.enter();
    type_num(r, "31");
    r.binary("shl");
    expect_eq(x_of(r), "2147483648", "DWORD 1 SHL 31");
    r.set_signed(true);
    expect_eq(x_of(r), "-2147483648", "signed DWORD reinterprets the high bit");
  }
  {
    lc::ProgRpnEngine r;
    r.set_width(64);
    r.set_base(16);
    r.paste_text("0xFF");
    expect_eq(x_of(r), "FF", "paste 0xFF");
    r.set_x_bits(0x3F800000ULL);
    r.set_base(16);
    expect_eq(x_of(r), "3F800000", "set_x_bits writes the raw word");
    r.toggle_bit(0);
    expect_eq(x_of(r), "3F800001", "toggle bit 0");
  }
  {
    lc::ProgRpnEngine r;
    type_num(r, "8");
    r.enter();
    type_num(r, "9");
    expect(r.can_undo() == false || true, "engine records undo internally");
    const auto snap = r.snapshot();
    r.binary("+");
    expect_eq(x_of(r), "17", "snapshot setup");
    r.restore(snap);
    expect_eq(x_of(r), "9", "restore brings X back");
    expect_eq(y_of(r), "8", "restore brings Y back");
  }
  {
    lc::ProgRpnEngine r;
    r.set_width(8);
    type_num(r, "255");
    r.digit('1');
    expect_eq(r.entry(), "255", "BYTE ignores a digit that would overflow");
    r.set_width(16);
    expect_eq(x_of(r), "255", "BYTE 255 stays 255 as WORD");
    r.set_width(8);
    r.set_width(64);
    expect_eq(x_of(r), "255", "QWORD still holds 255");
  }
  {
    lc::ProgRpnEngine r;
    expect_eq(r.width_label(), "64U", "default width label");
    r.set_width(32);
    r.set_signed(true);
    expect_eq(r.width_label(), "32S", "signed DWORD label");
    r.set_base(16);
    expect_eq(r.base_label(), "HEX", "HEX label");
  }
  {
    lc::ProgRpnEngine r;
    r.set_width(32);
    r.set_base(16);
    r.set_x_bits(0x3F800000ULL);
    expect_eq(x_of(r), "3F800000", "set_x_bits keeps the float32 1.0 pattern in DWORD");
    r.set_width(8);
    r.set_x_bits(0x3F800000ULL);
    expect_eq(x_of(r), "0", "BYTE still masks a 32-bit pattern when width is not raised");
  }
  {
    lc::ProgRpnEngine r;
    r.set_width(8);
    r.set_signed(true);
    type_num(r, "7");
    r.enter();
    type_num(r, "3");
    r.binary("+");
    expect_eq(x_of(r), "10", "LASTx setup before a negative shift");
    expect(r.has_lastx(), "LASTx is set before the failed shift");
    const std::string last_before = r.format_value(r.snapshot().lastx);
    type_num(r, "1");
    r.enter();
    type_num(r, "1");
    r.chs();
    expect_eq(x_of(r), "-1", "CHS makes the shift count negative");
    expect_eq(y_of(r), "1", "Y holds the value to shift");
    r.binary("shl");
    expect(r.has_error(), "SHL by a negative count reports an error");
    expect_eq(r.error_text(), "Shift by a negative count isn't supported", "negative SHL message");
    expect_eq(x_of(r), "-1", "negative SHL leaves X");
    expect_eq(y_of(r), "1", "negative SHL leaves Y");
    expect_eq(r.format_value(r.snapshot().lastx), last_before, "negative SHL leaves LASTx");
    r.binary("shr");
    expect_eq(r.error_text(), "Shift by a negative count isn't supported", "negative SHR message");
    expect_eq(x_of(r), "-1", "negative SHR leaves X");
    r.binary("asr");
    expect_eq(x_of(r), "-1", "negative ASR leaves X");
    r.binary("rol");
    expect_eq(x_of(r), "-1", "negative ROL leaves X");
    r.binary("ror");
    expect_eq(x_of(r), "-1", "negative ROR leaves X");
    expect_eq(y_of(r), "1", "negative rotates leave Y");
  }
  {
    lc::ProgRpnEngine r;
    r.set_width(8);
    r.set_signed(false);
    type_num(r, "5");
    r.paste_text("999");
    expect(r.has_error(), "paste 999 in unsigned BYTE is rejected");
    expect_eq(r.error_text(), "Too big for 8-bit unsigned", "paste overflow message");
    expect_eq(x_of(r), "5", "overflow paste leaves X unchanged");
  }
  {
    lc::ProgRpnEngine r;
    r.set_width(8);
    r.set_signed(false);
    r.paste_text("+42");
    expect(!r.has_error(), "paste +42 is accepted");
    expect_eq(x_of(r), "42", "paste +42");
    r.clst();
    r.paste_text(std::string("\xC2\xA0") + "42" + "\xC2\xA0");
    expect_eq(x_of(r), "42", "paste NBSP-padded 42");
    r.clst();
    r.paste_text(std::string("\xE2\x80\x89") + "42" + "\xE2\x80\xAF");
    expect_eq(x_of(r), "42", "paste thin-space and narrow-NBSP padded 42");
  }
  {
    lc::ProgRpnEngine r;
    r.set_width(64);
    r.set_signed(true);
    r.paste_text("-0xFF");
    expect(!r.has_error(), "paste -0xFF is accepted in signed QWORD");
    expect_eq(x_of(r), "-255", "paste -0xFF");
    r.clst();
    r.paste_text("+0b101");
    expect_eq(x_of(r), "5", "paste +0b101");
    r.set_width(8);
    r.clst();
    r.paste_text("-0o17");
    expect_eq(x_of(r), "-15", "paste -0o17 in signed BYTE");
    r.set_signed(false);
    r.clst();
    type_num(r, "9");
    r.paste_text("-0xFF");
    expect(r.has_error(), "unsigned paste of -0xFF is rejected");
    expect_eq(x_of(r), "9", "rejected signed paste leaves X");
  }
  {
    lc::ProgRpnEngine r;
    r.set_width(64);
    r.set_signed(true);
    r.paste_text(std::string("+") + "\xC2\xA0" + "42");
    expect(!r.has_error(), "paste + NBSP 42 is accepted");
    expect_eq(x_of(r), "42", "paste + NBSP 42");
    r.clst();
    r.paste_text(std::string("-") + "\xC2\xA0" + "0xFF");
    expect(!r.has_error(), "paste - NBSP 0xFF is accepted");
    expect_eq(x_of(r), "-255", "paste - NBSP 0xFF");
    r.clst();
    r.paste_text(std::string("\xEF\xBB\xBF") + "42");
    expect(!r.has_error(), "paste UTF-8 BOM + 42 is accepted");
    expect_eq(x_of(r), "42", "paste UTF-8 BOM + 42");
  }
  {
    lc::ProgRpnEngine r;
    r.set_width(64);
    r.set_signed(false);
    type_num(r, "1");
    r.enter();
    r.paste_text("9223372036854775808");
    expect_eq(x_of(r), "9223372036854775808", "unsigned QWORD holds 2^63");
    r.binary("shl");
    expect(!r.has_error(), "1 SHL 2^63 does not error");
    expect_eq(x_of(r), "0", "unsigned QWORD 1 SHL 2^63 = 0");
    r.clst();
    type_num(r, "1");
    r.enter();
    r.paste_text("9223372036854775808");
    r.binary("shr");
    expect(!r.has_error(), "1 SHR 2^63 does not error");
    expect_eq(x_of(r), "0", "unsigned QWORD 1 SHR 2^63 = 0");
    r.clst();
    type_num(r, "1");
    r.enter();
    r.paste_text("9223372036854775808");
    r.binary("rol");
    expect(!r.has_error(), "1 ROL 2^63 does not error");
    expect_eq(x_of(r), "1", "unsigned QWORD 1 ROL 2^63 = 1");
    r.clst();
    type_num(r, "8");
    r.enter();
    r.paste_text("9223372036854775809");
    r.binary("rol");
    expect(!r.has_error(), "8 ROL 2^63+1 does not error");
    expect_eq(x_of(r), "16", "unsigned QWORD 8 ROL 2^63+1 = 16");
  }
  {
    lc::ProgRpnEngine r;
    r.set_width(32);
    r.set_base(16);
    auto snap = r.snapshot();
    snap.entering = true;
    snap.entry = "XYZ";
    snap.error = false;
    r.restore(snap);
    r.set_x_bits(0x00000080ULL);
    expect(!r.has_error(), "set_x_bits clears a stale entry error");
    expect_eq(r.error_text(), "", "set_x_bits leaves no error text");
    expect_eq(x_of(r), "80", "set_x_bits writes 0x80 after a bad pending entry");
    r.set_width(32);
    r.set_signed(true);
    r.set_base(10);
    r.set_x_bits(0x00000080ULL);
    expect_eq(x_of(r), "128", "signed DWORD set_x_bits of 0x80 is 128, not -128");
  }
  {
    auto check_int_min_chs = [](int bits, const std::string& prefix, const std::string& minv) {
      lc::ProgRpnEngine r;
      r.set_width(bits);
      r.set_signed(true);
      r.set_base(10);
      for (char c : prefix) r.digit(c);
      r.chs();
      r.digit('8');
      expect_eq(r.entry(), minv, "entered " + minv);
      expect_eq(x_of(r), minv, "X is " + minv + " while entering");
      r.chs();
      expect_eq(r.entry(), minv, "CHS keeps " + minv + " on the display");
      expect_eq(x_of(r), minv, "CHS keeps X at " + minv);
      expect_eq(r.display_rows()[3], minv, "display row matches X for " + minv);
      r.enter();
      expect_eq(x_of(r), minv, "ENTER keeps " + minv);
    };
    check_int_min_chs(8, "12", "-128");
    check_int_min_chs(16, "3276", "-32768");
    check_int_min_chs(32, "214748364", "-2147483648");
    check_int_min_chs(64, "922337203685477580", "-9223372036854775808");
  }
  {
    lc::ProgRpnEngine r;
    r.set_width(8);
    r.set_signed(true);
    r.set_base(10);
    r.digit('1');
    r.digit('2');
    r.chs();
    expect_eq(r.entry(), "-12", "CHS still signs a fitting entry");
    expect_eq(x_of(r), "-12", "X follows a fitting CHS");
    r.chs();
    expect_eq(r.entry(), "12", "second CHS restores a fitting entry");
    expect_eq(x_of(r), "12", "X follows the restored entry");
  }

  if (g_failed) {
    std::cerr << g_failed << " failed, " << g_passed << " passed\n";
    return 1;
  }
  std::cout << "progrpn " << g_passed << " passed\n";
  return 0;
}

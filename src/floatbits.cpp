// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 LCOS <lcos@lunduke.com>

#include "floatbits.hpp"

#include "text.hpp"
#include "value.hpp"

#include <cstring>
#include <mpfr.h>
#include <vector>

namespace lc {

namespace {

int clamp_width(int width) {
  return width == 64 ? 64 : 32;
}

std::string exact_dyadic(const mpq_class& q_in) {
  mpq_class q = q_in;
  q.canonicalize();
  if (q == 0) return "0";
  const bool neg = q < 0;
  if (neg) q = -q;
  mpz_class num;
  mpz_class den;
  mpz_set(num.get_mpz_t(), q.get_num_mpz_t());
  mpz_set(den.get_mpz_t(), q.get_den_mpz_t());
  int twos = 0;
  int fives = 0;
  mpz_class d = den;
  while (d % 2 == 0) {
    d /= 2;
    ++twos;
  }
  while (d % 5 == 0) {
    d /= 5;
    ++fives;
  }
  if (d != 1) {
    std::string out = num.get_str() + "/" + den.get_str();
    if (neg) out = "-" + out;
    return out;
  }
  if (twos == 0 && fives == 0) {
    std::string out = num.get_str();
    if (neg && out != "0") out = "-" + out;
    return out;
  }
  const int places = twos > fives ? twos : fives;
  if (fives < places) {
    mpz_ui_pow_ui(d.get_mpz_t(), 5, static_cast<unsigned long>(places - fives));
    num *= d;
  }
  if (twos < places) {
    mpz_ui_pow_ui(d.get_mpz_t(), 2, static_cast<unsigned long>(places - twos));
    num *= d;
  }
  std::string digits = num.get_str();
  if (static_cast<int>(digits.size()) <= places) {
    digits = std::string(static_cast<std::size_t>(places + 1 - static_cast<int>(digits.size())), '0') + digits;
  }
  std::string out = digits.substr(0, digits.size() - static_cast<std::size_t>(places));
  const std::string frac = digits.substr(digits.size() - static_cast<std::size_t>(places));
  if (frac.find_first_not_of('0') != std::string::npos) {
    out.push_back('.');
    out += frac;
    while (!out.empty() && out.back() == '0') out.pop_back();
    if (!out.empty() && out.back() == '.') out.pop_back();
  }
  if (neg && out != "0") out = "-" + out;
  return out;
}

const char* kAscii[] = {
    "NUL", "SOH", "STX", "ETX", "EOT", "ENQ", "ACK", "BEL", "BS",  "HT",  "LF",  "VT",  "FF",
    "CR",  "SO",  "SI",  "DLE", "DC1", "DC2", "DC3", "DC4", "NAK", "SYN", "ETB", "CAN", "EM",
    "SUB", "ESC", "FS",  "GS",  "RS",  "US"};

}  // namespace

IeeeView decode_ieee(std::uint64_t bits, int width) {
  IeeeView view;
  view.width = clamp_width(width);
  view.mant_bits = view.width == 32 ? 23 : 52;
  view.exp_bits = view.width == 32 ? 8 : 11;
  view.bias = (1 << (view.exp_bits - 1)) - 1;
  const std::uint64_t mant_mask = view.mant_bits == 63 ? ~0ULL : ((1ULL << view.mant_bits) - 1);
  const std::uint64_t exp_mask = (1ULL << view.exp_bits) - 1;
  if (view.width == 32) bits &= 0xffffffffULL;
  view.sign = static_cast<int>((bits >> (view.width - 1)) & 1ULL);
  view.exponent = (bits >> view.mant_bits) & exp_mask;
  view.mantissa = bits & mant_mask;
  const bool neg = view.sign != 0;
  if (view.exponent == 0 && view.mantissa == 0) {
    view.kind = "zero";
    view.exact = neg ? "-0" : "0";
    return view;
  }
  if (view.exponent == exp_mask && view.mantissa == 0) {
    view.kind = "infinite";
    view.exact = neg ? "-inf" : "inf";
    return view;
  }
  if (view.exponent == exp_mask) {
    view.kind = "nan";
    view.exact = "nan";
    return view;
  }
  mpz_class significand;
  int power = 0;
  if (view.exponent == 0) {
    view.kind = "subnormal";
    significand = static_cast<unsigned long>(view.mantissa);
    power = 1 - view.bias - view.mant_bits;
  } else {
    view.kind = "normal";
    significand = static_cast<unsigned long>(view.mantissa);
    mpz_setbit(significand.get_mpz_t(), static_cast<mp_bitcnt_t>(view.mant_bits));
    power = static_cast<int>(view.exponent) - view.bias - view.mant_bits;
  }
  mpq_class mag;
  if (power >= 0) {
    mpz_class scaled = significand << power;
    mag = mpq_class(scaled);
  } else {
    mpz_class den;
    mpz_ui_pow_ui(den.get_mpz_t(), 2, static_cast<unsigned long>(-power));
    mag = mpq_class(significand, den);
  }
  mag.canonicalize();
  if (neg) mag = -mag;
  view.exact = exact_dyadic(mag);
  return view;
}

std::uint64_t encode_ieee(int sign, std::uint64_t exponent, std::uint64_t mantissa, int width) {
  const int w = clamp_width(width);
  const int mant_bits = w == 32 ? 23 : 52;
  const int exp_bits = w == 32 ? 8 : 11;
  const std::uint64_t mant_mask = (1ULL << mant_bits) - 1;
  const std::uint64_t exp_mask = (1ULL << exp_bits) - 1;
  std::uint64_t bits = (static_cast<std::uint64_t>(sign ? 1 : 0) << (w - 1)) |
                       ((exponent & exp_mask) << mant_bits) | (mantissa & mant_mask);
  if (w == 32) bits &= 0xffffffffULL;
  return bits;
}

std::uint64_t ieee_from_double_bits(double value) {
  std::uint64_t bits = 0;
  static_assert(sizeof(double) == 8, "IEEE-754 binary64");
  std::memcpy(&bits, &value, sizeof(bits));
  return bits;
}

std::uint64_t ieee_from_float_bits(float value) {
  std::uint32_t bits = 0;
  static_assert(sizeof(float) == 4, "IEEE-754 binary32");
  std::memcpy(&bits, &value, sizeof(bits));
  return bits;
}

std::uint64_t ieee_bits_from_value(const Value& value, int width) {
  width = clamp_width(width);
  if (!value.ok() || !value.dimensionless() || value.is_percent || value.is_date) return 0;
  if (value.is_rational() && mpz_cmp_ui(value.q().get_den_mpz_t(), 1) == 0) {
    mpz_class n;
    mpz_set(n.get_mpz_t(), value.q().get_num_mpz_t());
    if (n < 0) {
      mpz_class mod;
      mpz_ui_pow_ui(mod.get_mpz_t(), 2, static_cast<unsigned long>(width));
      n += mod;
    }
    mpz_class mask;
    mpz_ui_pow_ui(mask.get_mpz_t(), 2, static_cast<unsigned long>(width));
    mask -= 1;
    n &= mask;
    if (width == 32) return static_cast<std::uint64_t>(n.get_ui()) & 0xffffffffULL;
    if (n.fits_ulong_p()) return n.get_ui();
    mpz_class low = n;
    mpz_class low_mask;
    mpz_ui_pow_ui(low_mask.get_mpz_t(), 2, 64);
    low_mask -= 1;
    low &= low_mask;
    return low.fits_ulong_p() ? low.get_ui() : 0;
  }
  // Convert with IEEE round-to-nearest-even. mpq_get_d truncates toward zero
  // and leaves values such as 0.1 one ULP low.
  if (value.is_rational()) {
    mpfr_t rounded;
    mpfr_init2(rounded, width == 32 ? 24 : 53);
    mpfr_set_q(rounded, value.q().get_mpq_t(), MPFR_RNDN);
    std::uint64_t bits = 0;
    if (width == 32) bits = ieee_from_float_bits(mpfr_get_flt(rounded, MPFR_RNDN));
    else bits = ieee_from_double_bits(mpfr_get_d(rounded, MPFR_RNDN));
    mpfr_clear(rounded);
    return bits;
  }
  if (value.is_real() && value.real_ptr()) {
    if (width == 32) return ieee_from_float_bits(mpfr_get_flt(value.real_ptr(), MPFR_RNDN));
    return ieee_from_double_bits(mpfr_get_d(value.real_ptr(), MPFR_RNDN));
  }
  return 0;
}

mpz_class extract_field(const mpz_class& word, int lo, int hi) {
  if (hi < lo || lo < 0 || hi - lo > 100000) return 0;
  mpz_class v;
  mpz_fdiv_q_2exp(v.get_mpz_t(), word.get_mpz_t(), static_cast<mp_bitcnt_t>(lo));
  mpz_class mask;
  mpz_ui_pow_ui(mask.get_mpz_t(), 2, static_cast<unsigned long>(hi - lo + 1));
  mask -= 1;
  v &= mask;
  return v;
}

mpz_class insert_field(const mpz_class& word, int lo, int hi, const mpz_class& value, int width) {
  if (hi < lo || lo < 0) return word;
  if (width < 1) width = hi + 1;
  mpz_class mask;
  mpz_ui_pow_ui(mask.get_mpz_t(), 2, static_cast<unsigned long>(hi - lo + 1));
  mask -= 1;
  mpz_class field = value & mask;
  mpz_class clear = mask << lo;
  mpz_class out = word & ~clear;
  out |= field << lo;
  if (width > 0 && width < 100000) {
    mpz_class wide;
    mpz_ui_pow_ui(wide.get_mpz_t(), 2, static_cast<unsigned long>(width));
    wide -= 1;
    out &= wide;
  }
  return out;
}

std::string utf8_from_codepoint(std::uint32_t cp) {
  if (cp > 0x10FFFF || (cp >= 0xD800 && cp <= 0xDFFF)) return "";
  std::string out;
  if (cp < 0x80) {
    out.push_back(static_cast<char>(cp));
  } else if (cp < 0x800) {
    out.push_back(static_cast<char>(0xC0 | (cp >> 6)));
    out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
  } else if (cp < 0x10000) {
    out.push_back(static_cast<char>(0xE0 | (cp >> 12)));
    out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
    out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
  } else {
    out.push_back(static_cast<char>(0xF0 | (cp >> 18)));
    out.push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3F)));
    out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
    out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
  }
  return out;
}

const char* ascii_name(std::uint32_t cp) {
  if (cp < 32) return kAscii[cp];
  if (cp == 127) return "DEL";
  return nullptr;
}

bool parse_codepoint(const std::string& text, std::uint32_t& cp) {
  const std::string s = trim_copy(text);
  if (s.empty()) return false;
  if ((s.size() == 3 && s.front() == '\'' && s.back() == '\'') ||
      (s.size() >= 3 && s.front() == '"' && s.back() == '"')) {
    const std::string inner = s.substr(1, s.size() - 2);
    if (inner.size() == 1) {
      cp = static_cast<unsigned char>(inner[0]);
      return true;
    }
  }
  int base = 10;
  std::string digits = s;
  if (digits.size() > 2 && (digits[0] == 'U' || digits[0] == 'u') && digits[1] == '+') {
    digits = digits.substr(2);
    base = 16;
  } else if (digits.size() > 2 && digits[0] == '0' && (digits[1] == 'x' || digits[1] == 'X')) {
    digits = digits.substr(2);
    base = 16;
  }
  if (digits.empty()) return false;
  for (char c : digits) {
    const int h = (c >= '0' && c <= '9') ? c - '0' : (c >= 'a' && c <= 'f') ? c - 'a' + 10
                                                 : (c >= 'A' && c <= 'F')   ? c - 'A' + 10
                                                                            : -1;
    if (h < 0 || h >= base) return false;
  }
  try {
    unsigned long v = std::stoul(digits, nullptr, base);
    if (v > 0x10FFFFUL) return false;
    cp = static_cast<std::uint32_t>(v);
    return true;
  } catch (...) {
    return false;
  }
}

}  // namespace lc

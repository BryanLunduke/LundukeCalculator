// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 LCOS <lcos@lunduke.com>

#pragma once

#include <gmpxx.h>

#include <cstdint>
#include <string>
#include <vector>

namespace lc {

class Value;

struct IeeeView {
  int width = 32;
  int sign = 0;
  std::uint64_t exponent = 0;
  std::uint64_t mantissa = 0;
  int bias = 127;
  int mant_bits = 23;
  int exp_bits = 8;
  std::string kind;
  std::string exact;
};

IeeeView decode_ieee(std::uint64_t bits, int width);
std::uint64_t encode_ieee(int sign, std::uint64_t exponent, std::uint64_t mantissa, int width);
std::uint64_t ieee_from_double_bits(double value);
std::uint64_t ieee_from_float_bits(float value);
// Integer rationals keep their raw word bits. Non-integers and reals convert
// to IEEE-754 binary32/binary64 so 1.5 inspects as 1.5 rather than 0.
std::uint64_t ieee_bits_from_value(const Value& value, int width);

struct BitField {
  std::string name;
  int lo = 0;
  int hi = 0;
};

mpz_class extract_field(const mpz_class& word, int lo, int hi);
mpz_class insert_field(const mpz_class& word, int lo, int hi, const mpz_class& value, int width);

std::string utf8_from_codepoint(std::uint32_t cp);
const char* ascii_name(std::uint32_t cp);
bool parse_codepoint(const std::string& text, std::uint32_t& cp);

}  // namespace lc

// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 LCOS <lcos@lunduke.com>

#pragma once

#include <gmpxx.h>
#include <mpfr.h>

#include <memory>
#include <string>

namespace lc {

struct Dimensions {
  int L = 0;
  int M = 0;
  int T = 0;
  int K = 0;
  int B = 0;

  bool operator==(const Dimensions& o) const {
    return L == o.L && M == o.M && T == o.T && K == o.K && B == o.B;
  }
  bool operator!=(const Dimensions& o) const { return !(*this == o); }
  Dimensions operator+(const Dimensions& o) const {
    return {L + o.L, M + o.M, T + o.T, K + o.K, B + o.B};
  }
  Dimensions operator-(const Dimensions& o) const {
    return {L - o.L, M - o.M, T - o.T, K - o.K, B - o.B};
  }
  Dimensions operator*(int n) const {
    return {L * n, M * n, T * n, K * n, B * n};
  }
  bool none() const { return L == 0 && M == 0 && T == 0 && K == 0 && B == 0; }
  bool length_only() const { return L == 1 && M == 0 && T == 0 && K == 0 && B == 0; }
  bool time_only() const { return T == 1 && L == 0 && M == 0 && K == 0 && B == 0; }
};

struct RealBuf {
  mpfr_t x;
  explicit RealBuf(mpfr_prec_t prec);
  RealBuf(const RealBuf& o);
  RealBuf& operator=(const RealBuf& o);
  RealBuf(RealBuf&& o) noexcept;
  RealBuf& operator=(RealBuf&& o) noexcept;
  ~RealBuf();
};

// A quantity stored in SI base units (kelvin for absolute temperature).
// Rational values stay exact. Reals are used once a step is not rational.
class Value {
 public:
  Value();
  Value(const Value& o);
  Value& operator=(const Value& o);
  Value(Value&& o) noexcept;
  Value& operator=(Value&& o) noexcept;

  static Value rational(const mpq_class& q);
  static Value real(std::unique_ptr<RealBuf> r);
  static Value error(const std::string& message);

  bool ok() const;
  bool is_rational() const;
  bool is_real() const;
  bool dimensionless() const;

  const mpq_class& q() const { return q_; }
  mpfr_srcptr real_ptr() const;
  const std::string& error() const { return error_; }

  // Display coefficient (SI converted through the attached unit). Empty if not rational.
  bool try_shown(mpq_class& out) const;
  bool try_si(mpq_class& out) const;

  std::string format(bool fraction, int digits) const;
  // A form that parses back to the same value. No trailing ellipsis.
  std::string edit_text(bool fraction, int digits) const;

  Dimensions dim{};
  mpq_class unit_factor;
  mpq_class unit_offset;
  std::string unit_symbol;
  bool unit_locked = false;
  // Fuel consumption (L/100km) is stored as the reciprocal of distance/volume.
  bool unit_inverse = false;
  bool affine = false;
  bool temp_delta = false;
  bool is_percent = false;
  bool is_date = false;
  bool is_day_count = false;
  bool ambiguous_meter = false;
  bool customary = false;
  // True when this time came from hours, so a following "m" can mean minutes.
  bool hourish = false;
  // Pure calendar offset. calendar_months is the count (12 per year),
  // wide enough that a large count errors instead of wrapping.
  bool pure_calendar = false;
  long long calendar_months = 0;
  mpq_class meter_coef;

 private:
  enum class Kind { Empty, Rational, Real, Error };
  Kind kind_ = Kind::Empty;
  mpq_class q_;
  std::unique_ptr<RealBuf> real_;
  std::string error_;

  void copy_from(const Value& o);
};

mpq_class q_make(long num, long den = 1);
mpz_class z_pow_ui(unsigned long base, unsigned long exp);
std::string format_real(mpfr_srcptr x, int digits);
// Insert thousands separators into a plain decimal result. Leaves dates,
// fractions, durations, and anything already punctuated alone.
std::string group_digits(const std::string& text);

}  // namespace lc

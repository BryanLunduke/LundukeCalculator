// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 LCOS <lcos@lunduke.com>

#include "eval.hpp"

#include "date.hpp"
#include "fail.hpp"
#include "suggest.hpp"
#include "text.hpp"
#include "units.hpp"

#include <algorithm>
#include <cstdlib>
#include <chrono>
#include <cmath>
#include <ctime>
#include <limits>
#include <map>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace lc {

namespace {

std::string too_big() {
  return "That's too big to compute";
}

bool add_ll(long long a, long long b, long long& out);
bool mul_ll(long long a, long long b, long long& out);

struct CancelSignal {};

bool stop_requested(const Options& opt) {
  return opt.cancel && opt.cancel->load(std::memory_order_relaxed);
}

void check_stop(const Options& opt) {
  if (stop_requested(opt)) throw CancelSignal();
}

mpfr_prec_t prec_for(int digits) {
  if (digits < 1) digits = 1;
  if (digits > 1000000) digits = 1000000;
  const double bits = static_cast<double>(digits) * 3.321928094887362 + 80.0;
  return static_cast<mpfr_prec_t>(bits);
}

int clamp_bits(int bits) {
  if (bits < 1) return 1;
  if (bits > 64) return 64;
  return bits;
}

bool den1(const mpq_class& q) {
  return mpz_cmp_ui(q.get_den_mpz_t(), 1) == 0;
}

bool fits_long(const mpq_class& q, long& out) {
  if (!den1(q) || !mpz_fits_slong_p(q.get_num_mpz_t())) return false;
  out = mpz_get_si(q.get_num_mpz_t());
  return true;
}

mpz_class z_copy(mpz_srcptr p) {
  mpz_class z;
  mpz_set(z.get_mpz_t(), p);
  return z;
}

mpq_class q_from_z(const mpz_class& z) {
  mpz_class one;
  mpz_set_ui(one.get_mpz_t(), 1);
  mpq_class q(z, one);
  q.canonicalize();
  return q;
}

bool is_zero_q(const mpq_class& q) {
  return mpz_cmp_ui(q.get_num_mpz_t(), 0) == 0;
}

bool value_is_zero(const Value& v) {
  if (v.is_rational()) return is_zero_q(v.q());
  if (v.is_real() && v.real_ptr()) return mpfr_zero_p(v.real_ptr()) != 0;
  return false;
}

mpfr_prec_t prec_now(const Options& opt) {
  if (opt.eval_prec > 0) return static_cast<mpfr_prec_t>(opt.eval_prec);
  return prec_for(opt.digits);
}

std::unique_ptr<RealBuf> as_real(const Value& v, const Options& opt) {
  mpfr_prec_t prec = prec_now(opt);
  if (v.is_real() && v.real_ptr()) {
    prec = std::max(prec, mpfr_get_prec(v.real_ptr()));
  }
  auto r = std::make_unique<RealBuf>(prec);
  if (v.is_rational()) {
    mpfr_set_q(r->x, v.q().get_mpq_t(), MPFR_RNDN);
  } else if (v.real_ptr()) {
    mpfr_set(r->x, v.real_ptr(), MPFR_RNDN);
  }
  return r;
}

bool snap_integer(mpfr_srcptr x, mpq_class& out) {
  if (!mpfr_number_p(x)) return false;
  if (mpfr_zero_p(x)) {
    out = 0;
    return true;
  }
  mpfr_t nearest;
  mpfr_t diff;
  mpfr_t tol;
  mpfr_init2(nearest, mpfr_get_prec(x));
  mpfr_init2(diff, mpfr_get_prec(x));
  mpfr_init2(tol, 64);
  mpfr_round(nearest, x);
  mpfr_sub(diff, x, nearest, MPFR_RNDN);
  mpfr_abs(diff, diff, MPFR_RNDN);
  const long e = mpfr_get_exp(x);
  const long p = static_cast<long>(mpfr_get_prec(x));
  mpfr_set_ui_2exp(tol, 1, e - p + 12, MPFR_RNDN);
  const bool close = mpfr_cmp(diff, tol) <= 0;
  if (close) {
    mpz_t z;
    mpz_init(z);
    mpfr_get_z(z, nearest, MPFR_RNDN);
    out = q_from_z(z_copy(z));
    mpz_clear(z);
  }
  mpfr_clear(nearest);
  mpfr_clear(diff);
  mpfr_clear(tol);
  return close;
}

Value from_real_snapped(std::unique_ptr<RealBuf> real) {
  mpq_class snapped;
  if (snap_integer(real->x, snapped)) {
    return Value::rational(snapped);
  }
  return Value::real(std::move(real));
}

mpq_class pow_q(const mpq_class& base, long exp) {
  if (exp == 0) return q_make(1, 1);
  if (exp == std::numeric_limits<long>::min()) {
    throw Fail(too_big());
  }
  const bool neg = exp < 0;
  unsigned long e = static_cast<unsigned long>(neg ? -exp : exp);
  mpz_class nb;
  mpz_class db;
  mpz_pow_ui(nb.get_mpz_t(), base.get_num_mpz_t(), e);
  mpz_pow_ui(db.get_mpz_t(), base.get_den_mpz_t(), e);
  mpq_class r(nb, db);
  r.canonicalize();
  if (neg) {
    if (is_zero_q(r)) {
      throw Fail("Division by zero");
    }
    r = q_make(1, 1) / r;
    r.canonicalize();
  }
  return r;
}

bool sqrt_mpz(const mpz_class& n, mpz_class& root) {
  if (n < 0) return false;
  mpz_sqrt(root.get_mpz_t(), n.get_mpz_t());
  return root * root == n;
}

bool exact_sqrt_q(const mpq_class& q, mpq_class& out) {
  if (q < 0) return false;
  mpz_class nr;
  mpz_class dr;
  if (!sqrt_mpz(z_copy(q.get_num_mpz_t()), nr)) return false;
  if (!sqrt_mpz(z_copy(q.get_den_mpz_t()), dr)) return false;
  out = mpq_class(nr, dr);
  out.canonicalize();
  return true;
}

long estimate_bits(const mpq_class& q, long exp) {
  if (exp == std::numeric_limits<long>::min()) return std::numeric_limits<long>::max();
  if (exp < 0) exp = -exp;
  const long nb = static_cast<long>(mpz_sizeinbase(q.get_num_mpz_t(), 2));
  const long db = static_cast<long>(mpz_sizeinbase(q.get_den_mpz_t(), 2));
  const long width = nb + db;
  if (width > 0 && exp > std::numeric_limits<long>::max() / width) {
    return std::numeric_limits<long>::max();
  }
  return width * exp;
}

void today_ymd(const Options& opt, int& y, int& m, int& d) {
  if (opt.today_y > 0) {
    y = opt.today_y;
    m = opt.today_m;
    d = opt.today_d;
    return;
  }
  const std::time_t now = std::time(nullptr);
  std::tm tm{};
  localtime_r(&now, &tm);
  y = tm.tm_year + 1900;
  m = tm.tm_mon + 1;
  d = tm.tm_mday;
}

bool hex_word(const std::string& s) {
  if (s.empty()) return false;
  bool letter = false;
  for (char c : s) {
    const bool dig = (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
    if (!dig) return false;
    if ((c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F')) letter = true;
  }
  return letter;
}

struct Resolved {
  UnitInfo info;
  std::string symbol;
  bool plain_atom = false;
};

void scale_typography(UnitInfo& info, const Options& opt) {
  if (info.scale == 0) return;
  const mpq_class inch = q_make(127, 5000);
  const int dpi = opt.typography_dpi < 1 ? 96 : opt.typography_dpi;
  const int em = opt.em_pixels < 1 ? 16 : opt.em_pixels;
  mpq_class px = inch / dpi;
  px.canonicalize();
  if (info.scale == 2) {
    px *= em;
    px.canonicalize();
  }
  info.factor = px;
}

Resolved resolve_unit(const UNode& n, const Options& opt) {
  if (n.type == UNode::Type::Atom) {
    const UnitInfo* u = lookup_unit(n.name);
    if (!u) {
      throw Fail("Unknown unit '" + n.name + "'", false, n.begin, n.end);
    }
    if (u->temperature && n.exp != 1) {
      throw Fail("Can't raise a temperature to a power", false, n.begin, n.end);
    }
    if (u->inverse && n.exp != 1) {
      throw Fail("That fuel unit can't be raised to a power", false, n.begin, n.end);
    }
    Resolved r;
    r.info = *u;
    scale_typography(r.info, opt);
    r.symbol = n.symbol.empty() ? u->symbol : n.symbol;
    r.plain_atom = n.exp == 1;
    if (n.exp != 1) {
      r.info.factor = pow_q(r.info.factor, n.exp);
      r.info.dim = u->dim * n.exp;
      r.info.offset = 0;
      r.info.temperature = false;
      r.info.ambiguous_meter = false;
      r.info.customary = false;
      r.plain_atom = false;
    }
    return r;
  }
  if (n.kids.size() != 2) {
    throw Fail("That unit is incomplete");
  }
  Resolved left = resolve_unit(n.kids[0], opt);
  Resolved right = resolve_unit(n.kids[1], opt);
  if (left.info.temperature || right.info.temperature) {
    throw Fail("Can't combine temperatures into a compound unit");
  }
  Resolved r;
  r.symbol = n.symbol;
  r.info.found = true;
  r.info.symbol = n.symbol;
  r.plain_atom = false;
  if (n.type == UNode::Type::Mul) {
    r.info.factor = left.info.factor * right.info.factor;
    r.info.dim = left.info.dim + right.info.dim;
  } else {
    if (is_zero_q(right.info.factor)) {
      throw Fail("Division by zero");
    }
    r.info.factor = left.info.factor / right.info.factor;
    r.info.dim = left.info.dim - right.info.dim;
  }
  r.info.factor.canonicalize();
  return r;
}

Value reject_below_absolute_zero(Value v);

Value apply_resolved(const Value& coef, const Resolved& ru, const Options& opt) {
  if (!coef.ok()) return coef;
  if (coef.is_date || coef.is_day_count || coef.is_percent || coef.affine || coef.temp_delta ||
      !coef.dim.none()) {
    return Value::error("Put the unit right after a plain number");
  }
  const std::string symbol = ru.symbol.empty() ? ru.info.symbol : ru.symbol;
  if (ru.info.inverse) {
    if (!coef.is_rational()) return Value::error("That fuel figure needs an exact number");
    if (coef.q() == 0) return Value::error("That fuel figure can't be zero");
    mpq_class si = q_make(1, 1) / (coef.q() * ru.info.factor);
    si.canonicalize();
    Value v = Value::rational(si);
    v.dim = ru.info.dim;
    v.unit_factor = ru.info.factor;
    v.unit_symbol = symbol;
    v.unit_inverse = true;
    v.unit_locked = true;
    return v;
  }
  if (ru.info.temperature) {
    if (coef.is_rational()) {
      Value v = Value::rational(coef.q() * ru.info.factor + ru.info.offset);
      v.affine = true;
      v.dim.K = 1;
      v.unit_factor = ru.info.factor;
      v.unit_offset = ru.info.offset;
      v.unit_symbol = symbol;
      return v;
    }
    auto real = as_real(coef, opt);
    mpfr_mul_q(real->x, real->x, ru.info.factor.get_mpq_t(), MPFR_RNDN);
    mpfr_add_q(real->x, real->x, ru.info.offset.get_mpq_t(), MPFR_RNDN);
    Value v = Value::real(std::move(real));
    v.affine = true;
    v.dim.K = 1;
    v.unit_factor = ru.info.factor;
    v.unit_offset = ru.info.offset;
    v.unit_symbol = symbol;
    return v;
  }
  Value v;
  if (coef.is_rational()) {
    v = Value::rational(coef.q() * ru.info.factor);
    if (ru.plain_atom && ru.info.ambiguous_meter) {
      v.ambiguous_meter = true;
      v.meter_coef = coef.q();
    }
  } else {
    auto real = as_real(coef, opt);
    mpfr_mul_q(real->x, real->x, ru.info.factor.get_mpq_t(), MPFR_RNDN);
    v = Value::real(std::move(real));
  }
  v.dim = ru.info.dim;
  v.unit_factor = ru.info.factor;
  v.unit_offset = 0;
  v.unit_symbol = symbol;
  v.customary = ru.plain_atom && ru.info.customary;
  v.hourish = v.unit_symbol == "h" && v.dim.time_only();
  if (ru.plain_atom && ru.info.calendar != 0 && coef.is_rational() && den1(coef.q()) &&
      mpz_fits_slong_p(coef.q().get_num_mpz_t())) {
    const long n = mpz_get_si(coef.q().get_num_mpz_t());
    long long months = n;
    bool cal_ok = true;
    if (ru.info.calendar == 1) cal_ok = mul_ll(n, 12, months);
    if (cal_ok) {
      v.pure_calendar = true;
      v.calendar_months = months;
      if (ru.info.calendar == 2) {
        const long absn = n < 0 ? -n : n;
        v.unit_symbol = absn == 1 ? "month" : "months";
        v.dim = Dimensions{};
      }
    }
  }
  return reject_below_absolute_zero(v);
}

Value reject_below_absolute_zero(Value v) {
  if (!v.ok() || !v.affine) return v;
  if (v.is_rational() && v.q() < 0) {
    return Value::error("Temperature is below absolute zero");
  }
  if (v.is_real() && v.real_ptr() && mpfr_sgn(v.real_ptr()) < 0) {
    return Value::error("Temperature is below absolute zero");
  }
  return v;
}

bool scales_on_kelvin(const Value& v) {
  return v.affine && v.unit_offset == 0;
}

Value convert_resolved(const Value& v, const Resolved& ru) {
  if (!v.ok()) return v;
  const std::string symbol = ru.symbol.empty() ? ru.info.symbol : ru.symbol;
  if (v.temp_delta && ru.info.temperature) {
    // An interval scales with the target degree size and does not pick up
    // the affine offset. 10 °C of difference is 18 °F, not 50 °F.
    Value r = v;
    r.unit_symbol = symbol;
    r.unit_factor = ru.info.factor == 0 ? q_make(1, 1) : ru.info.factor;
    r.unit_offset = 0;
    r.unit_locked = true;
    r.ambiguous_meter = false;
    r.customary = false;
    r.temp_delta = true;
    r.affine = false;
    return r;
  }
  if (ru.info.temperature || v.affine) {
    if (!(ru.info.temperature && v.affine)) {
      const std::string from = dimension_name(v.dim, v.affine, v.temp_delta);
      return Value::error("Can't convert " + from + " to temperature");
    }
    Value r = v;
    r.unit_symbol = symbol;
    r.unit_factor = ru.info.factor;
    r.unit_offset = ru.info.offset;
    r.unit_locked = true;
    r.ambiguous_meter = false;
    r.customary = false;
    r.temp_delta = false;
    return reject_below_absolute_zero(r);
  }
  if (v.temp_delta) {
    return Value::error("Can't convert a temperature difference that way");
  }
  if (v.is_date || v.is_day_count || v.is_percent) {
    return Value::error("Can't convert that to " + symbol);
  }
  if (v.dim != ru.info.dim) {
    return Value::error("Can't convert " + dimension_name(v.dim, false, false) + " to " +
                        dimension_name(ru.info.dim, false, false));
  }
  Value r = v;
  r.unit_symbol = symbol;
  r.unit_factor = ru.info.factor;
  r.unit_offset = 0;
  r.unit_locked = true;
  r.unit_inverse = ru.info.inverse;
  r.ambiguous_meter = false;
  r.customary = false;
  return r;
}

void as_minutes(Value& m) {
  if (!m.is_rational()) return;
  const mpq_class coef = m.meter_coef;
  m = Value::rational(coef * 60);
  m.dim.T = 1;
  m.unit_factor = 60;
  m.unit_symbol = "min";
  m.ambiguous_meter = false;
  m.customary = false;
}

void reinterpret_minutes(Value& m, const Value& other) {
  // "m" is minutes only beside an hour term (3h 40m, 3h + 40m).
  // 5 m + 2 s stays meters and then fails the unit check.
  if (!m.ambiguous_meter || !m.is_rational()) return;
  if (other.ambiguous_meter) return;
  if (!other.hourish || other.affine) return;
  as_minutes(m);
}

Value add_mag(const Value& a, const Value& b, const Options& opt) {
  if (a.is_rational() && b.is_rational()) {
    return Value::rational(a.q() + b.q());
  }
  auto ar = as_real(a, opt);
  auto br = as_real(b, opt);
  mpfr_prec_t prec = std::max(mpfr_get_prec(ar->x), mpfr_get_prec(br->x));
  auto out = std::make_unique<RealBuf>(prec);
  mpfr_add(out->x, ar->x, br->x, MPFR_RNDN);
  return Value::real(std::move(out));
}

Value mul_mag(const Value& a, const Value& b, const Options& opt) {
  if (a.is_rational() && b.is_rational()) {
    return Value::rational(a.q() * b.q());
  }
  auto ar = as_real(a, opt);
  auto br = as_real(b, opt);
  auto out = std::make_unique<RealBuf>(std::max(mpfr_get_prec(ar->x), mpfr_get_prec(br->x)));
  mpfr_mul(out->x, ar->x, br->x, MPFR_RNDN);
  // sqrt(2)*sqrt(2) is exactly 2. Only snap when the product still has
  // fraction bits; a huge magnitude can sit on an integer just because the
  // significand ran out, and sin(sqrt(2)*10^50) needs that leftover.
  const long exp = static_cast<long>(mpfr_get_exp(out->x));
  const long prec = static_cast<long>(mpfr_get_prec(out->x));
  if (mpfr_number_p(out->x) && exp + 16 < prec) {
    return from_real_snapped(std::move(out));
  }
  return Value::real(std::move(out));
}

bool whole_shift(const Value& v, mpq_class& days, bool& whole) {
  whole = false;
  if (!v.ok() || !v.is_rational() || v.is_percent || v.affine || v.temp_delta) return false;
  if (v.is_date) return false;
  if (v.is_day_count || v.dim.none()) {
    days = v.q();
    whole = den1(days);
    return true;
  }
  if (v.dim.time_only()) {
    days = v.q() / 86400;
    days.canonicalize();
    whole = den1(days);
    return true;
  }
  return false;
}

Value scale_temp(const Value& temp, const Value& scalar, const Options& opt) {
  // Checked by the caller for multiply and divide. Negation still uses this
  // path, and a negative Celsius reading can stay above absolute zero.
  if (temp.is_rational() && scalar.is_rational()) {
    if (is_zero_q(temp.unit_factor)) return Value::error("That temperature scale is broken");
    const mpq_class display = (temp.q() - temp.unit_offset) / temp.unit_factor;
    const mpq_class nd = display * scalar.q();
    Value r = Value::rational(nd * temp.unit_factor + temp.unit_offset);
    r.affine = true;
    r.dim.K = 1;
    r.unit_factor = temp.unit_factor;
    r.unit_offset = temp.unit_offset;
    r.unit_symbol = temp.unit_symbol;
    r.unit_locked = temp.unit_locked;
    return reject_below_absolute_zero(r);
  }
  auto tr = as_real(temp, opt);
  auto sc = as_real(scalar, opt);
  mpfr_sub_q(tr->x, tr->x, temp.unit_offset.get_mpq_t(), MPFR_RNDN);
  mpfr_div_q(tr->x, tr->x, temp.unit_factor.get_mpq_t(), MPFR_RNDN);
  mpfr_mul(tr->x, tr->x, sc->x, MPFR_RNDN);
  mpfr_mul_q(tr->x, tr->x, temp.unit_factor.get_mpq_t(), MPFR_RNDN);
  mpfr_add_q(tr->x, tr->x, temp.unit_offset.get_mpq_t(), MPFR_RNDN);
  Value r = Value::real(std::move(tr));
  r.affine = true;
  r.dim.K = 1;
  r.unit_factor = temp.unit_factor;
  r.unit_offset = temp.unit_offset;
  r.unit_symbol = temp.unit_symbol;
  r.unit_locked = temp.unit_locked;
  return reject_below_absolute_zero(r);
}

Value add_temp(const Value& a, const Value& b, bool subtract, const Options& opt) {
  // A difference can sit on either side of a temperature: (20 C - 10 C) + 20 C.
  if (!subtract && a.temp_delta && b.affine) {
    return add_temp(b, a, false, opt);
  }
  if (a.affine && b.dimensionless() && !b.is_date && !b.is_percent && b.is_rational()) {
    const mpq_class delta = b.q() * a.unit_factor;
    Value r = Value::rational(a.q() + (subtract ? -delta : delta));
    r.affine = true;
    r.dim.K = 1;
    r.unit_factor = a.unit_factor;
    r.unit_offset = a.unit_offset;
    r.unit_symbol = a.unit_symbol;
    r.unit_locked = a.unit_locked;
    return reject_below_absolute_zero(r);
  }
  if (a.affine && b.affine) {
    if (!subtract) {
      return Value::error("Can't add two temperatures; subtract them or add an interval");
    }
    if (a.is_rational() && b.is_rational()) {
      Value r = Value::rational(a.q() - b.q());
      r.temp_delta = true;
      r.dim.K = 1;
      r.unit_factor = a.unit_factor == 0 ? q_make(1, 1) : a.unit_factor;
      r.unit_offset = 0;
      r.unit_symbol = a.unit_symbol;
      return r;
    }
  }
  if (a.affine && b.temp_delta && a.is_rational() && b.is_rational()) {
    Value r = Value::rational(a.q() + (subtract ? -b.q() : b.q()));
    r.affine = true;
    r.dim.K = 1;
    r.unit_factor = a.unit_factor;
    r.unit_offset = a.unit_offset;
    r.unit_symbol = a.unit_symbol;
    return reject_below_absolute_zero(r);
  }
  (void)opt;
  return Value::error(subtract ? "Can't subtract those temperatures" : "Can't add those temperatures");
}

std::string symbol_pow(const std::string& symbol, long exp) {
  if (symbol.empty() || exp == 1) return symbol;
  if (exp == 2 && symbol.find('^') == std::string::npos) return symbol + "^2";
  if (exp == 3 && symbol.find('^') == std::string::npos) return symbol + "^3";
  return symbol + "^" + std::to_string(exp);
}

bool take_integer(const Value& v, mpz_class& out, std::string& err) {
  if (!v.ok()) {
    err = v.error();
    return false;
  }
  if (v.affine || v.temp_delta || v.is_date || v.is_day_count || v.is_percent || !v.dim.none()) {
    err = "Bitwise operations need a plain integer";
    return false;
  }
  if (!v.is_rational() || !den1(v.q())) {
    err = "Bitwise operations need a whole number";
    return false;
  }
  out = z_copy(v.q().get_num_mpz_t());
  return true;
}

mpz_class bit_mask(int bits) {
  mpz_class m;
  mpz_ui_pow_ui(m.get_mpz_t(), 2, static_cast<unsigned long>(bits));
  m -= 1;
  return m;
}

mpz_class to_pattern(const mpz_class& n, int bits) {
  mpz_class mod;
  mpz_ui_pow_ui(mod.get_mpz_t(), 2, static_cast<unsigned long>(bits));
  mpz_class r;
  mpz_mod(r.get_mpz_t(), n.get_mpz_t(), mod.get_mpz_t());
  return r;
}

mpz_class from_pattern(const mpz_class& pattern, int bits, bool signed_mode) {
  if (!signed_mode) return pattern;
  mpz_class half;
  mpz_ui_pow_ui(half.get_mpz_t(), 2, static_cast<unsigned long>(bits - 1));
  if (pattern >= half) {
    mpz_class mod;
    mpz_ui_pow_ui(mod.get_mpz_t(), 2, static_cast<unsigned long>(bits));
    return pattern - mod;
  }
  return pattern;
}

Value finish_bits(const mpz_class& pattern, int bits, bool signed_mode) {
  return Value::rational(q_from_z(from_pattern(pattern, bits, signed_mode)));
}

// Display helper. Evaluation does not call this: the tape, ans, and names
// keep the exact value. format_programmer uses it so the current word is
// what the LCD and the base rows show. Non-integers truncate toward zero
// first, then the bits wrap. Changing BYTE to QWORD changes this view only.
Value mask_programmer(const Value& v, const Options& opt) {
  if (!opt.programmer || !v.ok()) return v;
  if (!v.is_rational() || v.is_percent || v.is_date || v.is_day_count || v.pure_calendar) return v;
  if (v.affine || v.temp_delta || !v.dim.none()) return v;
  mpz_class n;
  if (!den1(v.q())) {
    mpz_tdiv_q(n.get_mpz_t(), v.q().get_num_mpz_t(), v.q().get_den_mpz_t());
  } else {
    n = z_copy(v.q().get_num_mpz_t());
  }
  const int bits = clamp_bits(opt.word_bits);
  return finish_bits(to_pattern(n, bits), bits, opt.word_signed);
}

Value bit_not(const Value& v, const Options& opt) {
  mpz_class n;
  std::string err;
  if (!take_integer(v, n, err)) return Value::error(err);
  // NOT flips every bit of a word. Without a word size that is not a value.
  if (!opt.programmer) {
    return Value::error("Bitwise NOT needs a word size. Switch to Programmer mode.");
  }
  const int bits = clamp_bits(opt.word_bits);
  mpz_class p = to_pattern(n, bits);
  p = bit_mask(bits) ^ p;
  return finish_bits(p, bits, opt.word_signed);
}

Value bit_bin(const Value& a, const Value& b, const Options& opt, char op) {
  mpz_class na;
  mpz_class nb;
  std::string err;
  if (!take_integer(a, na, err)) return Value::error(err);
  if (!take_integer(b, nb, err)) return Value::error(err);
  // AND/OR/XOR stay exact integers. The programmer word size only changes
  // the view. Negative operands use infinite two's complement, which is
  // what GMP's bitwise ops already do. shl/shr/not still wrap in Programmer.
  (void)opt;
  mpz_class pr;
  if (op == '&') mpz_and(pr.get_mpz_t(), na.get_mpz_t(), nb.get_mpz_t());
  else if (op == '|') mpz_ior(pr.get_mpz_t(), na.get_mpz_t(), nb.get_mpz_t());
  else mpz_xor(pr.get_mpz_t(), na.get_mpz_t(), nb.get_mpz_t());
  return Value::rational(q_from_z(pr));
}

Value bit_shift(const Value& a, const Value& b, const Options& opt, bool right) {
  mpz_class na;
  std::string err;
  if (!take_integer(a, na, err)) return Value::error(err);
  if (!b.is_rational() || !den1(b.q())) return Value::error("Shift by a whole number of bits");
  if (!mpz_fits_slong_p(b.q().get_num_mpz_t())) return Value::error(too_big());
  const long count = mpz_get_si(b.q().get_num_mpz_t());
  if (count < 0) return Value::error("Shift by a negative count isn't supported");
  // Basic and Scientific shifts are exact integers. 1 shl 64 is 2^64.
  // A right shift divides by 2^count and rounds toward -infinity.
  // Programmer shifts stay inside the current word.
  if (!opt.programmer) {
    if (count > opt.max_bits) return Value::error(too_big());
    mpz_class r = na;
    if (!right) {
      mpz_mul_2exp(r.get_mpz_t(), r.get_mpz_t(), static_cast<mp_bitcnt_t>(count));
    } else if (count > 0) {
      mpz_fdiv_q_2exp(r.get_mpz_t(), r.get_mpz_t(), static_cast<mp_bitcnt_t>(count));
    }
    if (static_cast<long>(mpz_sizeinbase(r.get_mpz_t(), 2)) > opt.max_bits) return Value::error(too_big());
    return Value::rational(q_from_z(r));
  }
  const int bits = clamp_bits(opt.word_bits);
  mpz_class p = to_pattern(na, bits);
  const mpz_class half_cut = bit_mask(bits) ^ (bit_mask(bits) >> 1);
  const bool neg = opt.word_signed && mpz_tstbit(p.get_mpz_t(), bits - 1) != 0;
  (void)half_cut;
  if (count >= bits) {
    p = (right && neg) ? bit_mask(bits) : mpz_class(0);
  } else if (!right) {
    mpz_mul_2exp(p.get_mpz_t(), p.get_mpz_t(), static_cast<mp_bitcnt_t>(count));
    p = to_pattern(p, bits);
  } else if (!neg) {
    mpz_fdiv_q_2exp(p.get_mpz_t(), p.get_mpz_t(), static_cast<mp_bitcnt_t>(count));
  } else {
    mpz_fdiv_q_2exp(p.get_mpz_t(), p.get_mpz_t(), static_cast<mp_bitcnt_t>(count));
    mpz_class low;
    mpz_ui_pow_ui(low.get_mpz_t(), 2, static_cast<unsigned long>(bits - count));
    low -= 1;
    mpz_class high = bit_mask(bits) ^ low;
    p |= high;
    p = to_pattern(p, bits);
  }
  return finish_bits(p, bits, opt.word_signed);
}

Value make_pi(const Options& opt) {
  auto r = std::make_unique<RealBuf>(prec_now(opt));
  check_stop(opt);
  mpfr_const_pi(r->x, MPFR_RNDN);
  return Value::real(std::move(r));
}

Value make_e(const Options& opt) {
  auto r = std::make_unique<RealBuf>(prec_now(opt));
  mpfr_set_ui(r->x, 1, MPFR_RNDN);
  check_stop(opt);
  mpfr_exp(r->x, r->x, MPFR_RNDN);
  return Value::real(std::move(r));
}

bool exact_log10(const mpq_class& q, long& out) {
  if (q <= 0) return false;
  mpz_class num = z_copy(q.get_num_mpz_t());
  mpz_class den = z_copy(q.get_den_mpz_t());
  auto strip = [](mpz_class& n, unsigned p) {
    int c = 0;
    while (n != 0 && mpz_divisible_ui_p(n.get_mpz_t(), p)) {
      mpz_divexact_ui(n.get_mpz_t(), n.get_mpz_t(), p);
      ++c;
    }
    return c;
  };
  const int e2 = strip(num, 2) - strip(den, 2);
  const int e5 = strip(num, 5) - strip(den, 5);
  if (num == 1 && den == 1 && e2 == e5) {
    out = e2;
    return true;
  }
  return false;
}

enum class ExactKind { No, Yes, Undef };

ExactKind sin_exact(const mpq_class& deg, mpq_class& out) {
  long a = 0;
  if (!fits_long(deg, a)) return ExactKind::No;
  a %= 360;
  if (a < 0) a += 360;
  switch (a) {
    case 0:
    case 180: out = 0; return ExactKind::Yes;
    case 30:
    case 150: out = q_make(1, 2); return ExactKind::Yes;
    case 90: out = 1; return ExactKind::Yes;
    case 210:
    case 330: out = q_make(-1, 2); return ExactKind::Yes;
    case 270: out = -1; return ExactKind::Yes;
    default: return ExactKind::No;
  }
}

ExactKind cos_exact(const mpq_class& deg, mpq_class& out) {
  long a = 0;
  if (!fits_long(deg, a)) return ExactKind::No;
  a %= 360;
  if (a < 0) a += 360;
  switch (a) {
    case 0: out = 1; return ExactKind::Yes;
    case 60:
    case 300: out = q_make(1, 2); return ExactKind::Yes;
    case 90:
    case 270: out = 0; return ExactKind::Yes;
    case 120:
    case 240: out = q_make(-1, 2); return ExactKind::Yes;
    case 180: out = -1; return ExactKind::Yes;
    default: return ExactKind::No;
  }
}

ExactKind tan_exact(const mpq_class& deg, mpq_class& out) {
  long a = 0;
  if (!fits_long(deg, a)) return ExactKind::No;
  a %= 180;
  if (a < 0) a += 180;
  switch (a) {
    case 0: out = 0; return ExactKind::Yes;
    case 45: out = 1; return ExactKind::Yes;
    case 90: return ExactKind::Undef;
    case 135: out = -1; return ExactKind::Yes;
    default: return ExactKind::No;
  }
}

bool add_ll(long long a, long long b, long long& out) {
  if ((b > 0 && a > std::numeric_limits<long long>::max() - b) ||
      (b < 0 && a < std::numeric_limits<long long>::min() - b)) {
    return false;
  }
  out = a + b;
  return true;
}

bool mul_ll(long long a, long long b, long long& out) {
  const __int128 p = static_cast<__int128>(a) * static_cast<__int128>(b);
  if (p > std::numeric_limits<long long>::max() || p < std::numeric_limits<long long>::min()) {
    return false;
  }
  out = static_cast<long long>(p);
  return true;
}

// Combine unit symbols so km/h * h becomes km. * and / are left-associative
// and ^ binds to the atom that follows it. A cancelled product is empty.
std::string combine_unit_symbols(const std::string& left, const std::string& right, bool divide) {
  auto parse = [](const std::string& s, std::vector<std::pair<std::string, int>>& out) -> bool {
    if (s.empty()) return true;
    int sign = 1;
    std::size_t i = 0;
    while (i < s.size()) {
      if (s[i] == '*' || s[i] == '/') return false;
      const std::size_t start = i;
      while (i < s.size() && s[i] != '*' && s[i] != '/' && s[i] != '^') ++i;
      const std::string name = s.substr(start, i - start);
      if (name.empty()) return false;
      int exp = 1;
      if (i < s.size() && s[i] == '^') {
        ++i;
        const std::size_t es = i;
        if (i < s.size() && (s[i] == '+' || s[i] == '-')) ++i;
        if (i >= s.size() || s[i] < '0' || s[i] > '9') return false;
        while (i < s.size() && s[i] >= '0' && s[i] <= '9') ++i;
        try {
          exp = std::stoi(s.substr(es, i - es));
        } catch (...) {
          return false;
        }
      }
      if (name != "1") out.push_back({name, sign * exp});
      if (i >= s.size()) break;
      if (s[i] != '*' && s[i] != '/') return false;
      sign = s[i] == '/' ? -1 : 1;
      ++i;
    }
    return true;
  };
  std::vector<std::pair<std::string, int>> terms;
  if (!parse(left, terms)) return left + (divide ? "/" : "*") + right;
  const std::size_t mid = terms.size();
  if (!parse(right, terms)) return left + (divide ? "/" : "*") + right;
  if (divide) {
    for (std::size_t i = mid; i < terms.size(); ++i) terms[i].second = -terms[i].second;
  }
  std::vector<std::string> order;
  std::map<std::string, int> exp;
  for (const auto& t : terms) {
    if (!exp.count(t.first)) order.push_back(t.first);
    exp[t.first] += t.second;
  }
  auto piece = [](const std::string& name, int e) {
    if (e == 1) return name;
    return name + "^" + std::to_string(e);
  };
  std::vector<std::string> num;
  std::vector<std::string> den;
  for (const std::string& name : order) {
    const int e = exp[name];
    if (e > 0) num.push_back(piece(name, e));
    else if (e < 0) den.push_back(piece(name, -e));
  }
  auto join = [](const std::vector<std::string>& parts) {
    std::string s;
    for (std::size_t i = 0; i < parts.size(); ++i) {
      if (i) s += "*";
      s += parts[i];
    }
    return s;
  };
  if (num.empty() && den.empty()) return "";
  if (den.empty()) return join(num);
  if (num.empty()) {
    if (den.size() == 1) return "1/" + den[0];
    return "1/(" + join(den) + ")";
  }
  if (den.size() == 1) return join(num) + "/" + den[0];
  return join(num) + "/(" + join(den) + ")";
}

bool programmer_fraction(const Value& v, const Options& opt) {
  if (!opt.programmer || !v.ok() || !v.is_rational()) return false;
  if (v.is_percent || v.is_date || v.is_day_count || v.pure_calendar) return false;
  if (v.affine || v.temp_delta || !v.dim.none()) return false;
  return !den1(v.q());
}

}  // namespace

Value shift_date_months(const Value& date, long long months) {
  if (!date.is_rational() || !den1(date.q()) || !mpz_fits_slong_p(date.q().get_num_mpz_t())) {
    return Value::error("That date is outside the calendar this calculator can show");
  }
  const long serial = mpz_get_si(date.q().get_num_mpz_t());
  if (!calendar_serial_ok(serial)) {
    return Value::error("That date is outside the calendar this calculator can show");
  }
  int y = 0;
  int m = 0;
  int d = 0;
  civil_from_days(serial, y, m, d);
  long long idx = 0;
  const long long base = static_cast<long long>(y) * 12 + (m - 1);
  if (!add_ll(base, months, idx)) {
    return Value::error("That date is outside the calendar this calculator can show");
  }
  long long ny = idx / 12;
  long long nm = idx % 12;
  if (nm < 0) {
    nm += 12;
    ny -= 1;
  }
  if (ny < -9999 || ny > 9999) {
    return Value::error("That date is outside the calendar this calculator can show");
  }
  y = static_cast<int>(ny);
  m = static_cast<int>(nm) + 1;
  const int dim = days_in_month(y, m);
  if (d > dim) d = dim;
  Value r = Value::rational(days_from_civil(y, m, d));
  r.is_date = true;
  return r;
}

Value calendar_months_value(long long months) {
  mpz_class z(std::to_string(months));
  mpq_class q(z);
  q.canonicalize();
  Value r = Value::rational(q);
  r.pure_calendar = true;
  r.calendar_months = months;
  r.unit_factor = 1;
  r.unit_symbol = (months == 1 || months == -1) ? "month" : "months";
  return r;
}

Value date_plus_whole_days(const Value& date, const mpq_class& days) {
  const mpq_class sum = date.q() + days;
  if (!den1(sum) || !mpz_fits_slong_p(sum.get_num_mpz_t())) {
    return Value::error("That date is outside the calendar this calculator can show");
  }
  const long serial = mpz_get_si(sum.get_num_mpz_t());
  if (!calendar_serial_ok(serial)) {
    return Value::error("That date is outside the calendar this calculator can show");
  }
  Value r = Value::rational(sum);
  r.is_date = true;
  return r;
}

Value inverse_from_shown(const mpq_class& shown, const Value& like) {
  if (shown == 0) return Value::error("That fuel figure can't be zero");
  mpq_class si = q_make(1, 1) / (shown * like.unit_factor);
  si.canonicalize();
  Value r = Value::rational(si);
  r.dim = like.dim;
  r.unit_inverse = true;
  r.unit_factor = like.unit_factor;
  r.unit_symbol = like.unit_symbol;
  r.unit_locked = true;
  return r;
}

bool shown_of(const Value& v, mpq_class& out) {
  return v.is_rational() && v.try_shown(out);
}

Value add_values(const Value& aa, const Value& bb, const Options& opt) {
  Value a = aa;
  Value b = bb;
  if (!a.ok()) return a;
  if (!b.ok()) return b;
  reinterpret_minutes(a, b);
  reinterpret_minutes(b, a);

  // 15% + 84.20 is the same adjustment as 84.20 + 15%.
  if (a.is_percent && !b.is_percent) {
    return add_values(b, a, opt);
  }
  if (b.is_percent && !a.is_percent) {
    Value ratio = b;
    ratio.is_percent = false;
    Value factor = add_values(Value::rational(1), ratio, opt);
    if (!factor.ok()) return factor;
    return mul_values(a, factor, opt);
  }
  if (a.is_percent && b.is_percent && a.is_rational() && b.is_rational()) {
    Value r = Value::rational(a.q() + b.q());
    r.is_percent = true;
    return r;
  }
  if (a.is_percent) a.is_percent = false;
  if (b.is_percent) b.is_percent = false;

  if (a.is_date && b.is_date) {
    return Value::error("Can't add two dates. Subtract them to count the days.");
  }
  if (a.is_date || b.is_date) {
    const Value& date = a.is_date ? a : b;
    const Value& other = a.is_date ? b : a;
    if (other.pure_calendar) {
      return shift_date_months(date, other.calendar_months);
    }
    mpq_class days;
    bool whole = false;
    if (!whole_shift(other, days, whole)) {
      return Value::error("Add a number of days to a date");
    }
    if (!whole) return Value::error("Adding a time to a date needs a whole number of days");
    return date_plus_whole_days(date, days);
  }

  if (a.pure_calendar && b.pure_calendar &&
      ((!a.dim.time_only() && !b.dim.time_only()) || a.dim.time_only() != b.dim.time_only())) {
    long long sum = 0;
    if (!add_ll(a.calendar_months, b.calendar_months, sum)) return Value::error(too_big());
    return calendar_months_value(sum);
  }

  if (a.affine || b.affine || a.temp_delta || b.temp_delta) {
    if (b.affine && !a.affine && a.dimensionless()) {
      return add_temp(b, a, false, opt);
    }
    return add_temp(a, b, false, opt);
  }

  if (a.unit_inverse || b.unit_inverse) {
    mpq_class sa;
    mpq_class sb;
    if (a.unit_inverse && b.unit_inverse && a.unit_symbol == b.unit_symbol && shown_of(a, sa) &&
        shown_of(b, sb)) {
      return inverse_from_shown(sa + sb, a);
    }
    if (a.unit_inverse && b.dimensionless() && !b.is_date && shown_of(a, sa) && b.is_rational()) {
      return inverse_from_shown(sa + b.q(), a);
    }
    if (b.unit_inverse && a.dimensionless() && !a.is_date && shown_of(b, sb) && a.is_rational()) {
      return inverse_from_shown(sb + a.q(), b);
    }
    return Value::error("Convert both fuel figures to the same unit before adding");
  }

  if (a.dim != b.dim) {
    return Value::error("Can't add " + dimension_name(a.dim, a.affine, a.temp_delta) + " and " +
                        dimension_name(b.dim, b.affine, b.temp_delta));
  }

  Value r = add_mag(a, b, opt);
  r.dim = a.dim;
  r.ambiguous_meter = false;
  if (a.dim.time_only()) {
    r.unit_symbol.clear();
    r.unit_factor = 1;
    r.unit_offset = 0;
    r.unit_locked = false;
    r.customary = false;
    r.hourish = a.hourish || b.hourish;
    if (a.pure_calendar && b.pure_calendar) {
      long long sum = 0;
      if (!add_ll(a.calendar_months, b.calendar_months, sum)) return Value::error(too_big());
      r.pure_calendar = true;
      r.calendar_months = sum;
    }
    return r;
  }
  if (a.customary && b.customary && a.dim.length_only()) {
    r.customary = true;
    r.unit_symbol.clear();
    r.unit_factor = 1;
    r.unit_offset = 0;
    r.unit_locked = false;
    return r;
  }
  if (!a.unit_symbol.empty()) {
    r.unit_symbol = a.unit_symbol;
    r.unit_factor = a.unit_factor;
    r.unit_offset = a.unit_offset;
  } else {
    r.unit_symbol = b.unit_symbol;
    r.unit_factor = b.unit_factor;
    r.unit_offset = b.unit_offset;
  }
  r.unit_locked = false;
  r.customary = false;
  if (r.dim.none()) {
    r.unit_symbol.clear();
    r.unit_factor = 1;
    r.unit_offset = 0;
  }
  return r;
}

Value sub_values(const Value& aa, const Value& bb, const Options& opt) {
  Value a = aa;
  Value b = bb;
  if (!a.ok()) return a;
  if (!b.ok()) return b;
  reinterpret_minutes(a, b);
  reinterpret_minutes(b, a);

  if (a.is_percent && b.is_percent && a.is_rational() && b.is_rational()) {
    Value r = Value::rational(a.q() - b.q());
    r.is_percent = true;
    return r;
  }
  if (b.is_percent && !a.is_percent) {
    Value ratio = b;
    ratio.is_percent = false;
    Value factor = sub_values(Value::rational(1), ratio, opt);
    if (!factor.ok()) return factor;
    return mul_values(a, factor, opt);
  }
  if (a.is_percent) a.is_percent = false;
  if (b.is_percent) b.is_percent = false;

  if (a.is_date && b.is_date) {
    Value r = Value::rational(a.q() - b.q());
    r.is_day_count = true;
    return r;
  }
  if (a.is_date && b.pure_calendar) {
    return shift_date_months(a, -b.calendar_months);
  }
  if (a.is_date) {
    mpq_class days;
    bool whole = false;
    if (!whole_shift(b, days, whole)) return Value::error("Subtract a number of days from a date");
    if (!whole) return Value::error("Subtracting a time from a date needs a whole number of days");
    return date_plus_whole_days(a, -days);
  }

  if (a.affine || b.affine || a.temp_delta || b.temp_delta) {
    return add_temp(a, b, true, opt);
  }
  if (a.unit_inverse || b.unit_inverse) {
    mpq_class sa;
    mpq_class sb;
    if (a.unit_inverse && b.unit_inverse && a.unit_symbol == b.unit_symbol && shown_of(a, sa) &&
        shown_of(b, sb)) {
      return inverse_from_shown(sa - sb, a);
    }
    if (a.unit_inverse && b.dimensionless() && !b.is_date && shown_of(a, sa) && b.is_rational()) {
      return inverse_from_shown(sa - b.q(), a);
    }
    return Value::error("Convert both fuel figures to the same unit before subtracting");
  }
  if (a.dim != b.dim) {
    return Value::error("Can't subtract " + dimension_name(b.dim, false, false) + " from " +
                        dimension_name(a.dim, false, false));
  }
  Value neg = b;
  if (neg.is_rational()) neg = Value::rational(-neg.q());
  else if (neg.is_real()) {
    auto real = as_real(neg, opt);
    mpfr_neg(real->x, real->x, MPFR_RNDN);
    Value nv = Value::real(std::move(real));
    nv.dim = b.dim;
    nv.unit_factor = b.unit_factor;
    nv.unit_offset = b.unit_offset;
    nv.unit_symbol = b.unit_symbol;
    nv.customary = b.customary;
    neg = nv;
  }
  neg.dim = b.dim;
  neg.unit_factor = b.unit_factor;
  neg.unit_symbol = b.unit_symbol;
  neg.unit_offset = b.unit_offset;
  neg.customary = b.customary;
  neg.hourish = b.hourish;
  neg.pure_calendar = b.pure_calendar;
  long long neg_months = 0;
  if (b.pure_calendar && !mul_ll(b.calendar_months, -1, neg_months)) {
    return Value::error(too_big());
  }
  neg.calendar_months = neg_months;
  neg.ambiguous_meter = false;
  return add_values(a, neg, opt);
}

Value mul_values(const Value& aa, const Value& bb, const Options& opt) {
  Value a = aa;
  Value b = bb;
  if (!a.ok()) return a;
  if (!b.ok()) return b;
  if (a.is_percent && a.is_rational()) {
    a = Value::rational(a.q());
  }
  if (b.is_percent && b.is_rational()) {
    b = Value::rational(b.q());
  }
  a.is_percent = false;
  b.is_percent = false;
  if (a.is_date || b.is_date) return Value::error("Can't multiply a date");
  if ((a.affine && !b.dimensionless()) || (b.affine && !a.dimensionless())) {
    return Value::error("Can't multiply temperatures");
  }
  if (a.affine && b.dimensionless()) {
    if (!scales_on_kelvin(a)) {
      return Value::error("Can't multiply a Celsius or Fahrenheit temperature");
    }
    return scale_temp(a, b, opt);
  }
  if (b.affine && a.dimensionless()) {
    if (!scales_on_kelvin(b)) {
      return Value::error("Can't multiply a Celsius or Fahrenheit temperature");
    }
    return scale_temp(b, a, opt);
  }
  if (a.unit_inverse || b.unit_inverse) {
    mpq_class shown;
    if (a.unit_inverse && b.dimensionless() && !b.is_date && shown_of(a, shown) && b.is_rational()) {
      return inverse_from_shown(shown * b.q(), a);
    }
    if (b.unit_inverse && a.dimensionless() && !a.is_date && shown_of(b, shown) && a.is_rational()) {
      return inverse_from_shown(shown * a.q(), b);
    }
    return Value::error("Can't multiply those fuel figures");
  }

  Value r = mul_mag(a, b, opt);
  r.dim = a.dim + b.dim;
  r.ambiguous_meter = false;
  r.customary = false;
  r.unit_locked = false;
  r.unit_offset = 0;
  if (r.dim.none()) {
    if (a.pure_calendar != b.pure_calendar) {
      const Value& cal = a.pure_calendar ? a : b;
      const Value& sc = a.pure_calendar ? b : a;
      if (sc.is_rational() && den1(sc.q()) && mpz_fits_slong_p(sc.q().get_num_mpz_t())) {
        long long prod = 0;
        if (!mul_ll(cal.calendar_months, mpz_get_si(sc.q().get_num_mpz_t()), prod)) {
          return Value::error(too_big());
        }
        return calendar_months_value(prod);
      }
    }
    r.unit_factor = 1;
    r.unit_symbol.clear();
    return r;
  }
  if (!a.dim.none() && b.dim.none()) {
    r.unit_factor = a.unit_factor;
    r.unit_symbol = a.unit_symbol;
    r.hourish = a.hourish;
    r.customary = a.customary;
    if (a.pure_calendar && b.is_rational() && den1(b.q()) && mpz_fits_slong_p(b.q().get_num_mpz_t())) {
      long long prod = 0;
      if (!mul_ll(a.calendar_months, mpz_get_si(b.q().get_num_mpz_t()), prod)) {
        return Value::error(too_big());
      }
      r.pure_calendar = true;
      r.calendar_months = prod;
    }
  } else if (a.dim.none() && !b.dim.none()) {
    r.unit_factor = b.unit_factor;
    r.unit_symbol = b.unit_symbol;
    r.hourish = b.hourish;
    r.customary = b.customary;
    if (b.pure_calendar && a.is_rational() && den1(a.q()) && mpz_fits_slong_p(a.q().get_num_mpz_t())) {
      long long prod = 0;
      if (!mul_ll(b.calendar_months, mpz_get_si(a.q().get_num_mpz_t()), prod)) {
        return Value::error(too_big());
      }
      r.pure_calendar = true;
      r.calendar_months = prod;
    }
  } else {
    r.unit_factor = a.unit_factor * b.unit_factor;
    r.unit_factor.canonicalize();
    if (!a.unit_symbol.empty() && !b.unit_symbol.empty()) {
      r.unit_symbol = combine_unit_symbols(a.unit_symbol, b.unit_symbol, false);
    } else {
      r.unit_symbol = a.unit_symbol + b.unit_symbol;
    }
  }
  return r;
}

Value div_values(const Value& a, const Value& b, const Options& opt) {
  if (!a.ok()) return a;
  if (!b.ok()) return b;
  if (value_is_zero(b)) return Value::error("Division by zero");
  if (a.is_date || b.is_date) return Value::error("Can't divide a date");
  if (a.affine || b.affine) {
    if (a.affine && b.dimensionless() && !b.is_percent && b.is_rational() && !is_zero_q(b.q())) {
      if (!scales_on_kelvin(a)) {
        return Value::error("Can't divide a Celsius or Fahrenheit temperature");
      }
      Value inv = Value::rational(q_make(1, 1) / b.q());
      return scale_temp(a, inv, opt);
    }
    return Value::error("Can't divide temperatures");
  }
  if (a.unit_inverse || b.unit_inverse) {
    mpq_class shown;
    if (a.unit_inverse && b.dimensionless() && !b.is_date && shown_of(a, shown) && b.is_rational() &&
        !is_zero_q(b.q())) {
      return inverse_from_shown(shown / b.q(), a);
    }
    return Value::error("Can't divide those fuel figures");
  }
  Value r;
  if (a.is_rational() && b.is_rational()) {
    r = Value::rational(a.q() / b.q());
  } else {
    auto ar = as_real(a, opt);
    auto br = as_real(b, opt);
    mpfr_div(ar->x, ar->x, br->x, MPFR_RNDN);
    r = Value::real(std::move(ar));
  }
  r.dim = a.dim - b.dim;
  r.ambiguous_meter = false;
  r.customary = false;
  r.unit_locked = false;
  r.unit_offset = 0;
  if (r.dim.none()) {
    r.unit_factor = 1;
    r.unit_symbol.clear();
    return r;
  }
  mpq_class bf = b.unit_factor == 0 ? q_make(1, 1) : b.unit_factor;
  mpq_class af = a.unit_factor == 0 ? q_make(1, 1) : a.unit_factor;
  if (b.dim.none()) {
    r.unit_factor = af;
    r.unit_symbol = a.unit_symbol;
    r.customary = a.customary;
  } else if (a.dim.none()) {
    r.unit_factor = q_make(1, 1) / bf;
    r.unit_factor.canonicalize();
    r.unit_symbol = b.unit_symbol.empty() ? std::string() : combine_unit_symbols("1", b.unit_symbol, true);
  } else {
    r.unit_factor = af / bf;
    r.unit_factor.canonicalize();
    if (!a.unit_symbol.empty() && !b.unit_symbol.empty()) {
      r.unit_symbol = combine_unit_symbols(a.unit_symbol, b.unit_symbol, true);
    } else if (!a.unit_symbol.empty()) {
      r.unit_symbol = a.unit_symbol;
    } else if (!b.unit_symbol.empty()) {
      r.unit_symbol = combine_unit_symbols("1", b.unit_symbol, true);
    }
  }
  return r;
}

Value pow_values(const Value& base, const Value& exponent, const Options& opt) {
  if (!base.ok()) return base;
  if (!exponent.ok()) return exponent;
  if (exponent.is_date || exponent.affine || !exponent.dim.none()) {
    return Value::error("Exponents need to be plain numbers");
  }
  Value exp = exponent;
  if (exp.is_percent && exp.is_rational()) {
    exp = Value::rational(exp.q());
  }
  if (!exp.is_rational() && !exp.is_real()) return Value::error("Exponents need to be plain numbers");

  if (base.affine) return Value::error("Raise the temperature's number, not the temperature itself");

  long e = 0;
  if (exp.is_rational() && fits_long(exp.q(), e)) {
    if (e == std::numeric_limits<long>::min()) return Value::error(too_big());
    if (e == 0) {
      if (value_is_zero(base)) return Value::error("0^0 is undefined");
      return Value::rational(1);
    }
    if (base.is_rational()) {
      const bool tiny = base.q() == 0 || base.q() == 1 || base.q() == -1;
      if (!tiny) {
        const long est = estimate_bits(base.q(), e);
        if (est > opt.max_bits || std::llabs(static_cast<long long>(e)) > 10000000LL) {
          return Value::error(too_big());
        }
      }
      try {
        Value r = Value::rational(pow_q(base.q(), e));
        if (std::llabs(static_cast<long long>(e)) > 12 && !base.dim.none()) {
          return Value::error("That unit power is too large");
        }
        r.dim = base.dim * static_cast<int>(e);
        if (!base.dim.none()) {
          r.unit_factor = pow_q(base.unit_factor == 0 ? q_make(1, 1) : base.unit_factor, e);
          r.unit_symbol = symbol_pow(base.unit_symbol, e);
          r.unit_offset = 0;
        }
        if (r.dim.none()) {
          r.unit_symbol.clear();
          r.unit_factor = 1;
        }
        return r;
      } catch (const Fail& ex) {
        return Value::error(ex.what());
      }
    }
  }

  if (base.dim.none() && base.is_rational() && exp.is_rational() && base.q() >= 0) {
    long num = 0;
    long den = 0;
    if (mpz_fits_slong_p(exp.q().get_num_mpz_t()) && mpz_fits_slong_p(exp.q().get_den_mpz_t())) {
      num = mpz_get_si(exp.q().get_num_mpz_t());
      den = mpz_get_si(exp.q().get_den_mpz_t());
      // Integer roots up to the 64th. Both the numerator and the denominator
      // have to be perfect powers, or the result stays a real.
      if (den > 0 && den <= 64 && num <= 100000 && num >= -100000) {
        mpq_class powered;
        try {
          check_stop(opt);
          powered = pow_q(base.q(), num);
        } catch (const Fail& ex) {
          return Value::error(ex.what());
        }
        if (den == 1) return Value::rational(powered);
        mpz_class nr;
        mpz_class dr;
        const auto k = static_cast<unsigned long>(den);
        const bool ok_n = mpz_root(nr.get_mpz_t(), powered.get_num_mpz_t(), k) != 0;
        const bool ok_d = mpz_root(dr.get_mpz_t(), powered.get_den_mpz_t(), k) != 0;
        if (ok_n && ok_d) {
          mpq_class root(nr, dr);
          root.canonicalize();
          return Value::rational(root);
        }
      }
    }
  }

  if (base.is_rational() && base.q() < 0 && exp.is_rational() && !den1(exp.q())) {
    if (!mpz_fits_slong_p(exp.q().get_num_mpz_t()) || !mpz_fits_slong_p(exp.q().get_den_mpz_t())) {
      return Value::error("This power of a negative number isn't real");
    }
    const long num = mpz_get_si(exp.q().get_num_mpz_t());
    const long den = mpz_get_si(exp.q().get_den_mpz_t());
    // (-8)^(1/3) is -2. An even root of a negative stays undefined.
    if (den > 0 && (den % 2) == 1) {
      Value mag = pow_values(Value::rational(mpq_class(-base.q())), exp, opt);
      if (!mag.ok()) return mag;
      if ((num % 2) != 0) {
        if (mag.is_rational()) mag = Value::rational(-mag.q());
        else if (mag.is_real()) {
          auto real = as_real(mag, opt);
          mpfr_neg(real->x, real->x, MPFR_RNDN);
          mag = Value::real(std::move(real));
        }
      }
      return mag;
    }
    return Value::error("This power of a negative number isn't real");
  }
  if (base.is_rational() && base.q() < 0 && !(exp.is_rational() && den1(exp.q()))) {
    return Value::error("This power of a negative number isn't real");
  }
  auto br = as_real(base, opt);
  auto er = as_real(exp, opt);
  check_stop(opt);
  mpfr_pow(br->x, br->x, er->x, MPFR_RNDN);
  if (!mpfr_number_p(br->x)) return Value::error("That power isn't real");
  return from_real_snapped(std::move(br));
}

namespace {

Value factorial_of(const Value& v, const Options& opt) {
  if (!v.ok()) return v;
  if (!v.is_rational() || !v.dim.none() || v.is_date || v.affine) {
    return Value::error("Factorial is for whole numbers");
  }
  long n = 0;
  if (!fits_long(v.q(), n) || n < 0) return Value::error("Factorial is for whole numbers, 0 and up");
  if (n > opt.max_factorial) {
    return Value::error("That factorial is too big (limit is " + std::to_string(opt.max_factorial) + ")");
  }
  mpz_class r = 1;
  if (const char* hold = std::getenv("LUNDUKE_CALC_BUSY_HOLD")) {
    const int ms = std::atoi(hold);
    for (int waited = 0; waited < ms; waited += 20) {
      if (stop_requested(opt)) throw CancelSignal();
      std::this_thread::sleep_for(std::chrono::milliseconds(20));
    }
  }
  for (long i = 2; i <= n; ++i) {
    if (stop_requested(opt)) throw CancelSignal();
    if ((i & 63) == 0) std::this_thread::yield();
    r *= i;
    if (static_cast<long>(mpz_sizeinbase(r.get_mpz_t(), 2)) > opt.max_bits) {
      return Value::error(too_big());
    }
  }
  return Value::rational(q_from_z(r));
}

Value fn_sqrt(const Value& v, const Options& opt) {
  if (!v.ok()) return v;
  if (v.affine || v.is_date) return Value::error("Can't take the square root of that");
  if (v.is_rational() && v.q() < 0) return Value::error("Can't take the square root of a negative number");
  bool dims_ok = true;
  const int exps[] = {v.dim.L, v.dim.M, v.dim.T, v.dim.K, v.dim.B};
  for (int e : exps) {
    if (e % 2 != 0) dims_ok = false;
  }
  if (!dims_ok) return Value::error("Square root needs even unit powers, like ft^2");
  if (v.is_rational()) {
    mpq_class root;
    if (exact_sqrt_q(v.q(), root)) {
      Value r = Value::rational(root);
      r.dim = Dimensions{v.dim.L / 2, v.dim.M / 2, v.dim.T / 2, v.dim.K / 2, v.dim.B / 2};
      mpq_class froot;
      if (exact_sqrt_q(v.unit_factor == 0 ? q_make(1, 1) : v.unit_factor, froot)) {
        r.unit_factor = froot;
      } else {
        r.unit_factor = 1;
      }
      if (v.unit_symbol.size() > 2 && v.unit_symbol.substr(v.unit_symbol.size() - 2) == "^2") {
        r.unit_symbol = v.unit_symbol.substr(0, v.unit_symbol.size() - 2);
      } else if (r.dim.none()) {
        r.unit_symbol.clear();
        r.unit_factor = 1;
      }
      return r;
    }
  }
  auto real = as_real(v, opt);
  if (mpfr_sgn(real->x) < 0) return Value::error("Can't take the square root of a negative number");
  check_stop(opt);
  mpfr_sqrt(real->x, real->x, MPFR_RNDN);
  Value r = from_real_snapped(std::move(real));
  r.dim = Dimensions{v.dim.L / 2, v.dim.M / 2, v.dim.T / 2, v.dim.K / 2, v.dim.B / 2};
  return r;
}

// True when x is within a few ulps of an odd multiple of pi/2, where tan poles.
bool near_tan_pole(mpfr_srcptr x) {
  if (!x || !mpfr_number_p(x)) return false;
  const mpfr_prec_t prec = std::max<mpfr_prec_t>(mpfr_get_prec(x), 32);
  mpfr_t half_pi, quot, nearest, diff, tol;
  mpfr_init2(half_pi, prec);
  mpfr_init2(quot, prec);
  mpfr_init2(nearest, prec);
  mpfr_init2(diff, prec);
  mpfr_init2(tol, 64);
  mpfr_const_pi(half_pi, MPFR_RNDN);
  mpfr_div_2ui(half_pi, half_pi, 1, MPFR_RNDN);
  mpfr_div(quot, x, half_pi, MPFR_RNDN);
  mpfr_round(nearest, quot);
  mpfr_sub(diff, quot, nearest, MPFR_RNDN);
  mpfr_abs(diff, diff, MPFR_RNDN);
  const long p = static_cast<long>(prec);
  mpfr_set_ui_2exp(tol, 1, static_cast<mpfr_exp_t>(8 - p), MPFR_RNDN);
  const bool close = mpfr_cmp(diff, tol) <= 0;
  bool odd = false;
  if (close) {
    mpz_t z;
    mpz_init(z);
    mpfr_get_z(z, nearest, MPFR_RNDN);
    odd = mpz_odd_p(z) != 0;
    mpz_clear(z);
  }
  mpfr_clear(half_pi);
  mpfr_clear(quot);
  mpfr_clear(nearest);
  mpfr_clear(diff);
  mpfr_clear(tol);
  return close && odd;
}

bool exp_arg_too_big(const Value& a) {
  // exp(1000) is a few hundred digits. Past that the decimal blows up.
  mpq_class cap = 1000;
  if (a.is_rational()) {
    mpq_class mag = a.q() < 0 ? mpq_class(-a.q()) : a.q();
    return mag > cap;
  }
  if (a.is_real() && a.real_ptr()) {
    mpfr_t bound;
    mpfr_init2(bound, 64);
    mpfr_set_ui(bound, 1000, MPFR_RNDN);
    const bool big = mpfr_cmpabs(a.real_ptr(), bound) > 0;
    mpfr_clear(bound);
    return big;
  }
  return false;
}

// Bring a degree measure into [0, 360) with exact integer arithmetic.
mpq_class reduce_degrees(mpq_class q) {
  q.canonicalize();
  mpq_class turns = q / 360;
  mpz_class turns_floor;
  mpz_fdiv_q(turns_floor.get_mpz_t(), turns.get_num_mpz_t(), turns.get_den_mpz_t());
  q -= mpq_class(turns_floor) * 360;
  q.canonicalize();
  if (q < 0) {
    q += 360;
    q.canonicalize();
  }
  return q;
}

// Significand ceiling for argument reduction. Past this the angle is refused
// instead of allocating an unbounded MPFR number. 262144 bits is about
// 80,000 decimal digits of the angle, which covers sqrt(2)*10^50 easily and
// stops 10^(10^5) style arguments.
constexpr long kMaxTrigBits = 262144;

long angle_magnitude_bits(const Value& arg) {
  if (arg.is_rational()) {
    const long nb = static_cast<long>(mpz_sizeinbase(arg.q().get_num_mpz_t(), 2));
    const long db = static_cast<long>(mpz_sizeinbase(arg.q().get_den_mpz_t(), 2));
    return std::max(nb, db);
  }
  if (arg.is_real() && arg.real_ptr() && mpfr_number_p(arg.real_ptr())) {
    const long e = static_cast<long>(mpfr_get_exp(arg.real_ptr()));
    return e > 0 ? e : 0;
  }
  return 0;
}

// Bits required so reduction still has `digits` correct decimals.
// Negative means the angle is past kMaxTrigBits.
long trig_need_bits(const Value& arg, int digits) {
  // The cap is on the angle's magnitude, not on the user's digit setting.
  // sin(1) at 100,000 digits is ordinary; sin(2^300000) radians is refused.
  const long mag = angle_magnitude_bits(arg);
  if (mag > kMaxTrigBits) return -1;
  return mag + static_cast<long>(prec_for(digits)) + 64;
}

// A real computed at display precision has lost the low bits once its
// magnitude exceeds the spare significand. The exponent itself is still right,
// so the subtree can be evaluated again at trig_need_bits.
bool real_needs_reeval(const Value& arg, int digits) {
  if (!arg.is_real() || !arg.real_ptr() || !mpfr_number_p(arg.real_ptr())) return false;
  const long mag = angle_magnitude_bits(arg);
  const long have = static_cast<long>(mpfr_get_prec(arg.real_ptr()));
  const long fraction = have - mag;
  const long want = static_cast<long>(prec_for(digits));
  return fraction + 8 < want;
}

// x := x - 2π floor(x / 2π), at the precision x already has.
void reduce_mod_two_pi(mpfr_ptr x) {
  const mpfr_prec_t p = mpfr_get_prec(x);
  mpfr_t pi;
  mpfr_t two_pi;
  mpfr_t q;
  mpfr_init2(pi, p);
  mpfr_init2(two_pi, p);
  mpfr_init2(q, p);
  mpfr_const_pi(pi, MPFR_RNDN);
  mpfr_mul_2ui(two_pi, pi, 1, MPFR_RNDN);
  mpfr_div(q, x, two_pi, MPFR_RNDN);
  mpfr_floor(q, q);
  mpfr_mul(q, q, two_pi, MPFR_RNDN);
  mpfr_sub(x, x, q, MPFR_RNDN);
  mpfr_clear(pi);
  mpfr_clear(two_pi);
  mpfr_clear(q);
}

void reduce_mod_360(mpfr_ptr x) {
  const mpfr_prec_t p = mpfr_get_prec(x);
  mpfr_t q;
  mpfr_t full;
  mpfr_init2(q, p);
  mpfr_init2(full, p);
  mpfr_div_ui(q, x, 360, MPFR_RNDN);
  mpfr_floor(q, q);
  mpfr_mul_ui(full, q, 360, MPFR_RNDN);
  mpfr_sub(x, x, full, MPFR_RNDN);
  if (mpfr_sgn(x) < 0) mpfr_add_ui(x, x, 360, MPFR_RNDN);
  mpfr_clear(q);
  mpfr_clear(full);
}

Value trig(const std::string& name, const Value& arg, const Options& opt) {
  check_stop(opt);
  if (!arg.ok()) return arg;
  if (!arg.dimensionless() || arg.is_date || arg.is_percent) {
    return Value::error(name + " wants a plain number");
  }
  Value work = arg;
  if (opt.degrees && arg.is_rational()) {
    work = Value::rational(reduce_degrees(arg.q()));
  }
  if (opt.degrees && work.is_rational()) {
    mpq_class exact;
    ExactKind kind = ExactKind::No;
    if (name == "sin") kind = sin_exact(work.q(), exact);
    else if (name == "cos") kind = cos_exact(work.q(), exact);
    else if (name == "tan") kind = tan_exact(work.q(), exact);
    if (kind == ExactKind::Undef) return Value::error("Tangent is undefined there");
    if (kind == ExactKind::Yes) return Value::rational(exact);
  }
  const long need = trig_need_bits(work, opt.digits);
  if (need < 0) return Value::error("That angle is too large to reduce");

  mpfr_prec_t wide_prec = prec_for(opt.digits);
  if (work.is_real() && work.real_ptr()) wide_prec = mpfr_get_prec(work.real_ptr());
  else if (!opt.degrees) wide_prec = static_cast<mpfr_prec_t>(need);
  auto wide = std::make_unique<RealBuf>(wide_prec);
  if (work.is_rational()) mpfr_set_q(wide->x, work.q().get_mpq_t(), MPFR_RNDN);
  else if (work.is_real() && work.real_ptr()) mpfr_set(wide->x, work.real_ptr(), MPFR_RNDN);
  check_stop(opt);
  if (opt.degrees) {
    if (work.is_real()) reduce_mod_360(wide->x);
  } else {
    reduce_mod_two_pi(wide->x);
  }

  // The reduced angle is O(1). Display precision is enough for the function,
  // and it must not be raised or sin(pi) stops cancelling.
  const mpfr_prec_t prec = prec_for(opt.digits);
  auto real = std::make_unique<RealBuf>(prec);
  mpfr_set(real->x, wide->x, MPFR_RNDN);
  if (opt.degrees) {
    mpfr_t pi;
    mpfr_init2(pi, prec);
    check_stop(opt);
    mpfr_const_pi(pi, MPFR_RNDN);
    mpfr_mul(real->x, real->x, pi, MPFR_RNDN);
    mpfr_div_ui(real->x, real->x, 180, MPFR_RNDN);
    mpfr_clear(pi);
  }
  auto arg_real = std::make_unique<RealBuf>(prec);
  mpfr_set(arg_real->x, real->x, MPFR_RNDN);
  check_stop(opt);
  if (name == "sin") mpfr_sin(real->x, real->x, MPFR_RNDN);
  else if (name == "cos") mpfr_cos(real->x, real->x, MPFR_RNDN);
  else {
    if (mpfr_nan_p(real->x) || near_tan_pole(real->x)) {
      return Value::error("Tangent is undefined there");
    }
    check_stop(opt);
    mpfr_tan(real->x, real->x, MPFR_RNDN);
    if (!mpfr_number_p(real->x)) return Value::error("Tangent is undefined there");
  }
  if (mpfr_number_p(real->x) && !mpfr_zero_p(real->x)) {
    const long p = static_cast<long>(mpfr_get_prec(real->x));
    mpfr_t tol;
    mpfr_init2(tol, 64);
    mpfr_set_ui_2exp(tol, 1, static_cast<mpfr_exp_t>(16 - p), MPFR_RNDN);
    const bool noise = mpfr_cmpabs(real->x, tol) < 0 && mpfr_cmpabs(arg_real->x, tol) > 0;
    mpfr_clear(tol);
    if (noise) mpfr_set_zero(real->x, 1);
  }
  return from_real_snapped(std::move(real));
}

Value call_func(const std::string& name, const std::vector<Value>& args, const Options& opt) {
  auto need = [&](std::size_t n) -> bool { return args.size() == n; };
  for (const Value& a : args) {
    if (!a.ok()) return a;
  }
  if (name == "sin" || name == "cos" || name == "tan") {
    if (!need(1)) return Value::error(name + " expects one number");
    return trig(name, args[0], opt);
  }
  if (name == "sqrt") {
    if (!need(1)) return Value::error("sqrt expects one number");
    return fn_sqrt(args[0], opt);
  }
  if (name == "fact" || name == "factorial") {
    if (!need(1)) return Value::error("factorial expects one number");
    return factorial_of(args[0], opt);
  }
  if (name == "abs") {
    if (!need(1)) return Value::error("abs expects one number");
    if (args[0].affine && args[0].is_rational()) {
      if (is_zero_q(args[0].unit_factor)) return Value::error("That temperature scale is broken");
      mpq_class display = (args[0].q() - args[0].unit_offset) / args[0].unit_factor;
      display.canonicalize();
      if (display < 0) display = -display;
      Value r = Value::rational(display * args[0].unit_factor + args[0].unit_offset);
      r.affine = true;
      r.dim.K = 1;
      r.unit_factor = args[0].unit_factor;
      r.unit_offset = args[0].unit_offset;
      r.unit_symbol = args[0].unit_symbol;
      r.unit_locked = args[0].unit_locked;
      return r;
    }
    if (args[0].is_rational()) {
      Value r = args[0];
      if (r.q() < 0) r = Value::rational(-args[0].q());
      else r = Value::rational(args[0].q());
      r.dim = args[0].dim;
      r.unit_factor = args[0].unit_factor;
      r.unit_offset = args[0].unit_offset;
      r.unit_symbol = args[0].unit_symbol;
      r.affine = args[0].affine;
      r.temp_delta = args[0].temp_delta;
      r.unit_locked = args[0].unit_locked;
      r.customary = args[0].customary;
      if (args[0].is_percent) r.is_percent = true;
      return r;
    }
    auto real = as_real(args[0], opt);
    mpfr_abs(real->x, real->x, MPFR_RNDN);
    return Value::real(std::move(real));
  }
  if (name == "floor" || name == "ceil" || name == "round") {
    if (!need(1)) return Value::error(name + " expects one number");
    if (!args[0].dimensionless() || !args[0].is_rational()) {
      if (args[0].is_real()) {
        auto real = as_real(args[0], opt);
        if (name == "floor") mpfr_floor(real->x, real->x);
        else if (name == "ceil") mpfr_ceil(real->x, real->x);
        else mpfr_round(real->x, real->x);
        return from_real_snapped(std::move(real));
      }
    }
    if (!args[0].is_rational() || !args[0].dimensionless()) {
      return Value::error(name + " expects a plain number");
    }
    mpz_class ip;
    if (name == "floor") mpz_fdiv_q(ip.get_mpz_t(), args[0].q().get_num_mpz_t(), args[0].q().get_den_mpz_t());
    else if (name == "ceil") mpz_cdiv_q(ip.get_mpz_t(), args[0].q().get_num_mpz_t(), args[0].q().get_den_mpz_t());
    else {
      mpq_class doubled = args[0].q() * 2;
      mpz_class n;
      mpz_fdiv_q(n.get_mpz_t(), doubled.get_num_mpz_t(), doubled.get_den_mpz_t());
      // round half away via nearest: use mpfr-free bankers? half up:
      mpz_class num = z_copy(args[0].q().get_num_mpz_t());
      mpz_class den = z_copy(args[0].q().get_den_mpz_t());
      mpz_class qot;
      mpz_class rem;
      mpz_tdiv_qr(qot.get_mpz_t(), rem.get_mpz_t(), num.get_mpz_t(), den.get_mpz_t());
      if (rem < 0) rem = -rem;
      if (rem * 2 >= den) {
        if (args[0].q() >= 0) qot += 1;
        else qot -= 1;
      }
      ip = qot;
    }
    return Value::rational(q_from_z(ip));
  }
  if (name == "ln" || name == "log" || name == "log10" || name == "log2" || name == "exp") {
    if (!need(1)) return Value::error(name + " expects one number");
    const Value& a = args[0];
    if (!a.dimensionless() || a.is_date) return Value::error(name + " wants a plain number");
    if (name == "exp") {
      if (exp_arg_too_big(a)) return Value::error(too_big());
      if (a.is_rational() && is_zero_q(a.q())) return Value::rational(1);
    } else {
      if (a.is_rational() && a.q() < 0) return Value::error("Can't take the log of a negative number");
      if (a.is_rational() && is_zero_q(a.q())) return Value::error("Can't take the log of zero");
      if (a.is_rational() && is_zero_q(a.q() - 1) && (name == "ln" || name == "log" || name == "log10" || name == "log2")) {
        return Value::rational(0);
      }
      long p10 = 0;
      if (a.is_rational() && (name == "log" || name == "log10") && exact_log10(a.q(), p10)) {
        return Value::rational(p10);
      }
      if (a.is_rational() && name == "log2" && den1(a.q()) && a.q() > 0) {
        mpz_class n = z_copy(a.q().get_num_mpz_t());
        int c = 0;
        while (n > 1 && mpz_even_p(n.get_mpz_t())) {
          n /= 2;
          ++c;
        }
        if (n == 1) return Value::rational(c);
      }
    }
    auto real = as_real(a, opt);
    check_stop(opt);
    if (name == "ln") mpfr_log(real->x, real->x, MPFR_RNDN);
    else if (name == "log" || name == "log10") mpfr_log10(real->x, real->x, MPFR_RNDN);
    else if (name == "log2") mpfr_log2(real->x, real->x, MPFR_RNDN);
    else mpfr_exp(real->x, real->x, MPFR_RNDN);
    if (!mpfr_number_p(real->x)) return Value::error("That logarithm isn't defined");
    return from_real_snapped(std::move(real));
  }
  if (name == "cbrt") {
    if (!need(1)) return Value::error("cbrt expects one number");
    if (args[0].is_rational() && args[0].dim.none()) {
      mpz_class nr;
      mpz_class dr;
      const int neg = args[0].q() < 0;
      mpz_class num = z_copy(args[0].q().get_num_mpz_t());
      if (neg) num = -num;
      mpz_class den = z_copy(args[0].q().get_den_mpz_t());
      if (mpz_root(nr.get_mpz_t(), num.get_mpz_t(), 3) && mpz_root(dr.get_mpz_t(), den.get_mpz_t(), 3)) {
        if (neg) nr = -nr;
        mpq_class root(nr, dr);
        root.canonicalize();
        return Value::rational(root);
      }
    }
    auto real = as_real(args[0], opt);
    check_stop(opt);
    mpfr_cbrt(real->x, real->x, MPFR_RNDN);
    return from_real_snapped(std::move(real));
  }
  if (name == "asin" || name == "acos" || name == "atan") {
    if (!need(1)) return Value::error(name + " expects one number");
    if (!args[0].dimensionless() || !args[0].is_rational()) {
      // fall through to mpfr below if real
    }
    if (args[0].is_rational()) {
      const mpq_class q = args[0].q();
      if (name == "atan" && is_zero_q(q)) return Value::rational(0);
      if (name == "asin" && is_zero_q(q)) return Value::rational(0);
      if (name == "acos" && q == 1) return Value::rational(0);
      if (opt.degrees) {
        if (name == "asin" && q == q_make(1, 2)) return Value::rational(30);
        if (name == "asin" && q == 1) return Value::rational(90);
        if (name == "asin" && q == -1) return Value::rational(-90);
        if (name == "asin" && q == q_make(-1, 2)) return Value::rational(-30);
        if (name == "acos" && is_zero_q(q)) return Value::rational(90);
        if (name == "acos" && q == q_make(1, 2)) return Value::rational(60);
        if (name == "atan" && q == 1) return Value::rational(45);
        if (name == "atan" && q == -1) return Value::rational(-45);
      }
    }
    auto real = as_real(args[0], opt);
    check_stop(opt);
    if (name == "asin") mpfr_asin(real->x, real->x, MPFR_RNDN);
    else if (name == "acos") mpfr_acos(real->x, real->x, MPFR_RNDN);
    else mpfr_atan(real->x, real->x, MPFR_RNDN);
    if (!mpfr_number_p(real->x)) return Value::error(name + " isn't defined for that number");
    if (opt.degrees) {
      mpfr_t pi;
      mpfr_init2(pi, mpfr_get_prec(real->x));
      mpfr_const_pi(pi, MPFR_RNDN);
      mpfr_mul_ui(real->x, real->x, 180, MPFR_RNDN);
      mpfr_div(real->x, real->x, pi, MPFR_RNDN);
      mpfr_clear(pi);
    }
    return from_real_snapped(std::move(real));
  }
  if (name == "sinh" || name == "cosh" || name == "tanh") {
    if (!need(1)) return Value::error(name + " expects one number");
    if (name != "tanh" && exp_arg_too_big(args[0])) return Value::error(too_big());
    auto real = as_real(args[0], opt);
    check_stop(opt);
    if (name == "sinh") mpfr_sinh(real->x, real->x, MPFR_RNDN);
    else if (name == "cosh") mpfr_cosh(real->x, real->x, MPFR_RNDN);
    else mpfr_tanh(real->x, real->x, MPFR_RNDN);
    return from_real_snapped(std::move(real));
  }
  if (name == "mod") {
    if (!need(2)) return Value::error("mod expects two numbers");
    if (!args[0].is_rational() || !args[1].is_rational()) return Value::error("mod expects plain numbers");
    if (args[0].is_date || args[1].is_date || args[0].affine || args[1].affine) {
      return Value::error("mod needs values of the same kind");
    }
    if (args[0].dim != args[1].dim || args[0].is_percent != args[1].is_percent) {
      return Value::error("mod needs values of the same kind");
    }
    if (value_is_zero(args[1])) return Value::error("Division by zero");
    // Floored remainder, sign follows the divisor, for whole numbers and fractions.
    mpq_class q = args[0].q() / args[1].q();
    mpz_class fl;
    mpz_fdiv_q(fl.get_mpz_t(), q.get_num_mpz_t(), q.get_den_mpz_t());
    mpq_class rem = args[0].q() - args[1].q() * q_from_z(fl);
    rem.canonicalize();
    Value r = Value::rational(rem);
    r.dim = args[0].dim;
    r.unit_factor = args[0].unit_factor;
    r.unit_symbol = args[0].unit_symbol;
    r.customary = args[0].customary;
    r.is_percent = args[0].is_percent;
    if (r.dim.none() && !r.is_percent) {
      r.unit_symbol.clear();
      r.unit_factor = 1;
      r.customary = false;
    }
    return r;
  }
  if (name == "gcd" || name == "lcm") {
    if (!need(2)) return Value::error(name + " expects two whole numbers");
    if (!args[0].is_rational() || !args[1].is_rational() || !den1(args[0].q()) || !den1(args[1].q())) {
      return Value::error(name + " expects two whole numbers");
    }
    mpz_class r;
    if (name == "gcd") mpz_gcd(r.get_mpz_t(), args[0].q().get_num_mpz_t(), args[1].q().get_num_mpz_t());
    else mpz_lcm(r.get_mpz_t(), args[0].q().get_num_mpz_t(), args[1].q().get_num_mpz_t());
    return Value::rational(q_from_z(r));
  }
  if (name == "min" || name == "max") {
    if (args.size() < 2) return Value::error(name + " expects at least two numbers");
    auto compatible = [](const Value& a, const Value& b) {
      if (a.is_date != b.is_date || a.is_percent != b.is_percent) return false;
      if (a.affine != b.affine || a.temp_delta != b.temp_delta) return false;
      if (a.pure_calendar != b.pure_calendar) return false;
      return a.dim == b.dim;
    };
    for (std::size_t i = 1; i < args.size(); ++i) {
      if (!compatible(args[0], args[i])) {
        return Value::error(name + " needs values of the same kind");
      }
    }
    Value best = args[0];
    for (std::size_t i = 1; i < args.size(); ++i) {
      bool less = false;
      if (best.is_rational() && args[i].is_rational()) less = args[i].q() < best.q();
      else {
        auto br = as_real(best, opt);
        auto ar = as_real(args[i], opt);
        less = mpfr_cmp(ar->x, br->x) < 0;
      }
      if (name == "min" && less) best = args[i];
      if (name == "max" && !less && !(best.is_rational() && args[i].is_rational() && args[i].q() == best.q())) {
        best = args[i];
      }
    }
    return best;
  }
  if (name == "atan2") {
    if (!need(2)) return Value::error("atan2 expects y and x");
    const Value& yv = args[0];
    const Value& xv = args[1];
    if (!yv.dimensionless() || !xv.dimensionless() || yv.is_date || xv.is_date || yv.is_percent || xv.is_percent) {
      return Value::error("atan2 wants two plain numbers");
    }
    if (value_is_zero(yv) && value_is_zero(xv)) return Value::error("atan2(0, 0) is undefined");
    if (yv.is_rational() && xv.is_rational()) {
      const bool y0 = is_zero_q(yv.q());
      const bool x0 = is_zero_q(xv.q());
      const bool yp = yv.q() > 0;
      const bool xp = xv.q() > 0;
      if (y0 && xp) return Value::rational(0);
      if (opt.degrees) {
        if (yp && x0) return Value::rational(90);
        if (!yp && !y0 && x0) return Value::rational(-90);
        if (y0 && !xp && !x0) return Value::rational(180);
        if (yv.q() == xv.q() && yp) return Value::rational(45);
        if (yv.q() == -xv.q() && yv.q() < 0 && xv.q() > 0) return Value::rational(-45);
        if (yv.q() == xv.q() && yv.q() < 0) return Value::rational(-135);
        if (yv.q() == -xv.q() && yp && xv.q() < 0) return Value::rational(135);
      }
    }
    auto yy = as_real(yv, opt);
    auto xx = as_real(xv, opt);
    check_stop(opt);
    mpfr_atan2(yy->x, yy->x, xx->x, MPFR_RNDN);
    if (!mpfr_number_p(yy->x)) return Value::error("atan2 isn't defined for that pair");
    if (opt.degrees) {
      mpfr_t pi;
      mpfr_init2(pi, mpfr_get_prec(yy->x));
      mpfr_const_pi(pi, MPFR_RNDN);
      mpfr_mul_ui(yy->x, yy->x, 180, MPFR_RNDN);
      mpfr_div(yy->x, yy->x, pi, MPFR_RNDN);
      mpfr_clear(pi);
    }
    return from_real_snapped(std::move(yy));
  }
  if (name == "pow") {
    if (!need(2)) return Value::error("pow expects a base and an exponent");
    return pow_values(args[0], args[1], opt);
  }
  if (name == "and" || name == "or" || name == "xor") {
    if (!need(2)) return Value::error(name + " expects two integers");
    const char op = name == "and" ? '&' : name == "or" ? '|' : '^';
    return bit_bin(args[0], args[1], opt, op);
  }
  if (name == "not") {
    if (!need(1)) return Value::error("not expects one integer");
    return bit_not(args[0], opt);
  }
  if (name == "shl" || name == "shr") {
    if (!need(2)) return Value::error(name + " expects a value and a count");
    return bit_shift(args[0], args[1], opt, name == "shr");
  }
  return Value::error("Unknown function '" + name + "'");
}

Value eval_ident(const std::string& name, const Environment& env, const Options& opt) {
  if (ieq(name, "ans") || name == "_") {
    if (!env.has_ans) return Value::error("No previous result yet");
    return env.ans;
  }
  const auto it = env.vars.find(name);
  if (it != env.vars.end()) return it->second;
  if (ieq(name, "pi")) return make_pi(opt);
  if (ieq(name, "e")) return make_e(opt);
  if (ieq(name, "phi")) {
    auto r = std::make_unique<RealBuf>(prec_for(opt.digits));
    mpfr_sqrt_ui(r->x, 5, MPFR_RNDN);
    mpfr_add_ui(r->x, r->x, 1, MPFR_RNDN);
    mpfr_div_ui(r->x, r->x, 2, MPFR_RNDN);
    return Value::real(std::move(r));
  }
  if (opt.bare_hex && hex_word(name) && !known_unit(name)) {
    mpz_class z;
    if (mpz_set_str(z.get_mpz_t(), name.c_str(), 16) == 0) {
      return Value::rational(q_from_z(z));
    }
  }
  const int month = month_from_name(name);
  if (month != 0) {
    return Value::error(std::string(month_name(month)) + " needs a day, for example Dec 25");
  }
  return Value::error("Unknown name '" + name + "'");
}

struct Runner {
  Environment& env;
  // By value so a trig call can raise eval_prec while it re-evaluates its
  // argument, then put the caller's precision back.
  Options opt;
  int depth = 0;
  int err_begin_ = -1;
  int err_end_ = -1;

  Value eval_additive(const Node* n) {
    struct Term {
      const Node* node;
      int sign;
    };
    std::vector<Term> terms;
    const Node* cur = n;
    while (cur && cur->kind == Node::Kind::Binary && cur->kids.size() == 2 &&
           (cur->text == "+" || cur->text == "-")) {
      terms.push_back(Term{cur->kids[1].get(), cur->text == "-" ? -1 : 1});
      cur = cur->kids[0].get();
    }
    std::reverse(terms.begin(), terms.end());
    Value acc = eval(cur);
    std::size_t i = 0;
    while (i < terms.size()) {
      if (!acc.ok()) return acc;
      Value t = eval(terms[i].node);
      if (!t.ok()) return t;
      if (acc.is_date && t.pure_calendar) {
        // Sum a run of month/year offsets, then shift the original day once.
        long long months = 0;
        while (true) {
          const long long delta = terms[i].sign < 0 ? -t.calendar_months : t.calendar_months;
          if (!add_ll(months, delta, months)) return Value::error(too_big());
          ++i;
          if (i >= terms.size()) break;
          t = eval(terms[i].node);
          if (!t.ok()) return t;
          if (!t.pure_calendar) break;
        }
        acc = shift_date_months(acc, months);
        if (!acc.ok() || i >= terms.size()) continue;
      }
      if (terms[i].sign < 0) acc = sub_values(acc, t, opt);
      else acc = add_values(acc, t, opt);
      ++i;
    }
    return acc;
  }

  Value eval_product(const Node* n) {
    struct Step {
      const Node* node;
      std::string op;
    };
    std::vector<Step> steps;
    const Node* cur = n;
    while (cur && cur->kind == Node::Kind::Binary && cur->kids.size() == 2 &&
           (cur->text == "*" || cur->text == "/" || cur->text == "mod" || cur->text == "of")) {
      steps.push_back(Step{cur->kids[1].get(), cur->text});
      cur = cur->kids[0].get();
    }
    std::reverse(steps.begin(), steps.end());
    Value acc = eval(cur);
    for (const Step& step : steps) {
      if (!acc.ok()) return acc;
      Value rhs = eval(step.node);
      if (!rhs.ok()) return rhs;
      if (step.op == "*") acc = mul_values(acc, rhs, opt);
      else if (step.op == "/") acc = div_values(acc, rhs, opt);
      else if (step.op == "of") {
        if (acc.is_percent && acc.is_rational()) acc = Value::rational(acc.q());
        acc.is_percent = false;
        acc = mul_values(acc, rhs, opt);
      } else {
        std::vector<Value> args{acc, rhs};
        acc = call_func("mod", args, opt);
      }
    }
    return acc;
  }

  Value eval_node(const Node* n);
  Value eval(const Node* n) {
    struct Depth {
      int& d;
      explicit Depth(int& d) : d(d) { ++d; }
      ~Depth() { --d; }
    };
    if (!n) return Value::error("Nothing to evaluate");
    if (stop_requested(opt)) throw CancelSignal();
    // Postfix chains (1%%%%…) are built iteratively, so the parser's depth
    // guard never sees them. 256 frames stays inside the stack even with
    // ASan red zones; 2048 overflowed it.
    if (depth > 256) throw Fail("That expression is nested too deeply");
    Depth guard(depth);
    const int before = err_begin_;
    Value v = eval_node(n);
    // Sample after the node returns so a chain of sines stops between calls
    // instead of finishing every mpfr_sin that was already entered.
    if (stop_requested(opt)) throw CancelSignal();
    if (!v.ok() && before < 0 && err_begin_ < 0) {
      err_begin_ = n->begin;
      err_end_ = n->end;
    }
    return v;
  }
};

Value negate_value(const Value& v) {
  if (!v.ok()) return v;
  // Unary minus used to go through mul_values, which drops is_percent.
  // Negate the quantity and keep the percent flag, units, and calendar fields.
  if (v.is_date) return Value::error("Can't multiply a date");
  Value out = v;
  if (v.is_rational()) {
    out = Value::rational(-v.q());
  } else if (v.is_real()) {
    auto real = as_real(v, Options{});
    mpfr_neg(real->x, real->x, MPFR_RNDN);
    out = Value::real(std::move(real));
  } else {
    return Value::error("Nothing to evaluate");
  }
  out.dim = v.dim;
  out.unit_factor = v.unit_factor;
  out.unit_offset = v.unit_offset;
  out.unit_symbol = v.unit_symbol;
  out.unit_locked = v.unit_locked;
  out.unit_inverse = v.unit_inverse;
  out.affine = v.affine;
  out.temp_delta = v.temp_delta;
  out.is_percent = v.is_percent;
  out.is_date = v.is_date;
  out.is_day_count = v.is_day_count;
  out.ambiguous_meter = v.ambiguous_meter;
  out.customary = v.customary;
  out.hourish = v.hourish;
  out.pure_calendar = v.pure_calendar;
  out.calendar_months = v.calendar_months;
  out.meter_coef = v.meter_coef;
  if (out.pure_calendar) {
    long long months = 0;
    if (!mul_ll(v.calendar_months, -1, months)) return Value::error(too_big());
    out.calendar_months = months;
  }
  return out;
}

Value Runner::eval_node(const Node* n) {
  if (!n) return Value::error("Nothing to evaluate");
  switch (n->kind) {
      case Node::Kind::Number:
        return Value::rational(n->number);
      case Node::Kind::Ident:
        return eval_ident(n->text, env, opt);
      case Node::Kind::Unary: {
        if (n->kids.empty()) return Value::error("Incomplete expression");
        Value v = eval(n->kids[0].get());
        if (!v.ok()) return v;
        if (n->text == "-") {
          // Affine temperatures negate on the displayed scale, not in kelvin.
          if (v.affine) return reject_below_absolute_zero(scale_temp(v, Value::rational(-1), opt));
          return negate_value(v);
        }
        if (n->text == "%") {
          if (!v.dimensionless() || v.is_date || !v.is_rational()) {
            return Value::error("Percent needs a plain number");
          }
          Value p = Value::rational(v.q() / 100);
          p.is_percent = true;
          return p;
        }
        if (n->text == "!") return factorial_of(v, opt);
        if (n->text == "not") return bit_not(v, opt);
        return Value::error("Unknown operator");
      }
      case Node::Kind::Binary: {
        if (n->kids.size() != 2) return Value::error("Incomplete expression");
        if (n->text == "+" || n->text == "-") return eval_additive(n);
        if (n->text == "*" || n->text == "/" || n->text == "mod" || n->text == "of") return eval_product(n);
        if (n->text == "and" || n->text == "or" || n->text == "xor" || n->text == "shl" || n->text == "shr") {
          Value l = eval(n->kids[0].get());
          Value r = eval(n->kids[1].get());
          std::vector<Value> args{l, r};
          return call_func(n->text, args, opt);
        }
        Value l = eval(n->kids[0].get());
        Value r = eval(n->kids[1].get());
        if (n->text == "+") return add_values(l, r, opt);
        if (n->text == "-") return sub_values(l, r, opt);
        if (n->text == "*") return mul_values(l, r, opt);
        if (n->text == "/") return div_values(l, r, opt);
        if (n->text == "^") return pow_values(l, r, opt);
        if (n->text == "of") {
          if (l.is_percent && l.is_rational()) l = Value::rational(l.q());
          l.is_percent = false;
          return mul_values(l, r, opt);
        }
        if (n->text == "mod") {
          std::vector<Value> args{l, r};
          return call_func("mod", args, opt);
        }
        return Value::error("Unknown operator");
      }
      case Node::Kind::Call: {
        // Trig arguments are evaluated again when display precision cannot
        // see the bits below the top of a large irrational. The cap is
        // kMaxTrigBits (262144). ans stays the exact previous result; only
        // this subtree is recomputed.
        if ((n->text == "sin" || n->text == "cos" || n->text == "tan") && n->kids.size() == 1) {
          Value arg = eval(n->kids[0].get());
          if (!arg.ok()) return arg;
          if (real_needs_reeval(arg, opt.digits)) {
            const long need = trig_need_bits(arg, opt.digits);
            if (need < 0) return Value::error("That angle is too large to reduce");
            const long saved = opt.eval_prec;
            opt.eval_prec = need;
            arg = eval(n->kids[0].get());
            opt.eval_prec = saved;
            if (!arg.ok()) return arg;
          } else if (!opt.degrees && trig_need_bits(arg, opt.digits) < 0) {
            // Exact degree rationals reduce with integer arithmetic and are
            // not subject to the bit cap. Radian rationals are.
            return Value::error("That angle is too large to reduce");
          }
          return trig(n->text, arg, opt);
        }
        std::vector<Value> args;
        args.reserve(n->kids.size());
        for (const auto& k : n->kids) {
          args.push_back(eval(k.get()));
        }
        return call_func(n->text, args, opt);
      }
      case Node::Kind::Unit: {
        if (n->kids.empty()) return Value::error("Missing a number before the unit");
        Value coef = eval(n->kids[0].get());
        try {
          Resolved ru = resolve_unit(n->unit, opt);
          return apply_resolved(coef, ru, opt);
        } catch (const Fail& e) {
          if (err_begin_ < 0 && e.begin >= 0) {
            err_begin_ = e.begin;
            err_end_ = e.end;
          }
          return Value::error(e.what());
        }
      }
      case Node::Kind::Convert: {
        if (n->kids.empty()) return Value::error("Nothing to convert");
        Value v = eval(n->kids[0].get());
        try {
          Resolved ru = resolve_unit(n->unit, opt);
          return convert_resolved(v, ru);
        } catch (const Fail& e) {
          if (err_begin_ < 0 && e.begin >= 0) {
            err_begin_ = e.begin;
            err_end_ = e.end;
          }
          return Value::error(e.what());
        }
      }
      case Node::Kind::Assign: {
        if (n->kids.empty()) return Value::error("Expected a value after '='");
        // Names keep the exact value. Programmer word size is a view.
        Value v = eval(n->kids[0].get());
        if (!v.ok()) return v;
        env.vars[n->text] = v;
        return v;
      }
      case Node::Kind::Date: {
        int y = 0;
        int m = 0;
        int d = 0;
        if (n->today || n->tomorrow || n->yesterday) {
          today_ymd(opt, y, m, d);
          long day = days_from_civil(y, m, d);
          if (n->tomorrow) ++day;
          if (n->yesterday) --day;
          Value v = Value::rational(day);
          v.is_date = true;
          return v;
        }
        y = n->year;
        m = n->month;
        d = n->day;
        if (y == 0) {
          int ty = 0;
          int tm = 0;
          int td = 0;
          today_ymd(opt, ty, tm, td);
          y = ty;
        }
        if (!valid_ymd(y, m, d)) {
          if (m < 1 || m > 12) {
            return Value::error("Month " + std::to_string(m) + " is out of range");
          }
          const char* named = month_name(m);
          const std::string label = (named && named[0]) ? std::string(named) : ("month " + std::to_string(m));
          return Value::error(label + " " + std::to_string(d) +
                              (n->year ? ", " + std::to_string(y) : std::string()) + " isn't a real date");
        }
        Value v = Value::rational(days_from_civil(y, m, d));
        v.is_date = true;
        return v;
      }
      case Node::Kind::Aggregate: {
        if (env.above.empty()) {
          if (n->text == "average") return Value::error("Nothing above to average");
          return Value::rational(0);
        }
        Value sum = env.above[0];
        for (std::size_t i = 1; i < env.above.size(); ++i) {
          sum = add_values(sum, env.above[i], opt);
          if (!sum.ok()) return sum;
        }
        if (n->text == "average") {
          return div_values(sum, Value::rational(q_make(static_cast<long>(env.above.size()), 1)), opt);
        }
        return sum;
      }
      case Node::Kind::Density: {
        if (n->kids.empty()) return Value::error("Name the ingredient after a volume");
        Value vol = eval(n->kids[0].get());
        if (!vol.ok()) return vol;
        if (!(vol.dim.L == 3 && vol.dim.M == 0 && vol.dim.T == 0 && vol.dim.K == 0 && vol.dim.B == 0)) {
          return Value::error("Ingredient amounts start from a volume, for example 1 cup flour");
        }
        const UnitInfo* cup = lookup_unit("cup");
        if (!cup || !vol.is_rational()) return Value::error("That ingredient amount needs an exact volume");
        const mpq_class grams = grams_per_us_cup(n->text);
        if (grams == 0 && !known_ingredient(n->text)) return Value::error("Unknown ingredient '" + n->text + "'");
        mpq_class per_m3 = (grams / 1000) / cup->factor;
        per_m3.canonicalize();
        Value mass = Value::rational(vol.q() * per_m3);
        mass.dim.M = 1;
        mass.unit_factor = 1;
        mass.unit_symbol = "kg";
        return mass;
      }
      case Node::Kind::Phrase: {
        std::vector<Value> args;
        args.reserve(n->kids.size());
        for (const auto& kid : n->kids) {
          Value v = eval(kid.get());
          if (!v.ok()) return v;
          args.push_back(std::move(v));
        }
        auto ratio = [](const Value& v, mpq_class& q) {
          if (!v.is_rational() || v.is_date || v.affine || v.is_percent) return false;
          if (!v.dimensionless()) return false;
          q = v.q();
          return true;
        };
        if (n->text == "off" && args.size() == 2) {
          mpq_class p;
          if (!ratio(args[0], p)) return Value::error("Percent off needs a plain percent");
          Value factor = Value::rational(q_make(1, 1) - p / 100);
          return mul_values(args[1], factor, opt);
        }
        if (n->text == "whatpct" && args.size() == 2) {
          if (!args[0].is_rational() || !args[1].is_rational()) return Value::error("That percent needs exact numbers");
          if (args[1].q() == 0) return Value::error("Division by zero");
          Value r = div_values(args[0], args[1], opt);
          if (!r.ok()) return r;
          if (!r.is_rational() || !r.dimensionless()) return Value::error("Those two values aren't a percent");
          r.is_percent = true;
          return r;
        }
        if (n->text == "ofwhat" && args.size() == 2) {
          mpq_class p;
          if (!ratio(args[0], p) || p == 0) return Value::error("That percent needs a non-zero number");
          if (!args[1].is_rational()) return Value::error("That amount needs to be exact");
          Value denom = Value::rational(p / 100);
          return div_values(args[1], denom, opt);
        }
        if (n->text == "tip" && args.size() >= 2) {
          mpq_class p;
          if (!ratio(args[0], p)) return Value::error("A tip needs a plain percent");
          Value rate = Value::rational(p / 100);
          Value tip = mul_values(args[1], rate, opt);
          if (!tip.ok()) return tip;
          if (args.size() == 2) return tip;
          Value total = add_values(args[1], tip, opt);
          if (!total.ok()) return total;
          return div_values(total, args[2], opt);
        }
        if (n->text == "split" && args.size() == 2) {
          return div_values(args[0], args[1], opt);
        }
        if ((n->text == "increase" || n->text == "decrease") && args.size() == 2) {
          mpq_class p;
          if (!ratio(args[1], p)) return Value::error("That percent needs a plain number");
          const mpq_class signed_p = n->text == "decrease" ? -p : p;
          Value factor = Value::rational(q_make(1, 1) + signed_p / 100);
          return mul_values(args[0], factor, opt);
        }
        if (n->text == "change" && args.size() == 2) {
          if (!args[0].is_rational() || !args[1].is_rational()) return Value::error("Percent change needs exact numbers");
          if (args[0].q() == 0) return Value::error("Can't measure a change from zero");
          Value delta = sub_values(args[1], args[0], opt);
          if (!delta.ok()) return delta;
          Value r = div_values(delta, args[0], opt);
          if (!r.ok()) return r;
          if (!r.is_rational() || !r.dimensionless()) return Value::error("Those two values aren't a percent change");
          r.is_percent = true;
          return r;
        }
        return Value::error("That phrase isn't one this calculator knows");
      }
    }
    return Value::error("Can't evaluate that");
}

std::string grouped_bin(const std::string& bits) {
  std::string out;
  for (std::size_t i = 0; i < bits.size(); ++i) {
    if (i > 0 && (bits.size() - i) % 4 == 0) out.push_back(' ');
    out.push_back(bits[i]);
  }
  return out;
}

std::string upper_hex(std::string s) {
  for (char& c : s) {
    if (c >= 'a' && c <= 'f') c = static_cast<char>(c - 'a' + 'A');
  }
  return s;
}

}  // namespace

ParseOutput Engine::parse(const std::string& input, const Options& opt) const {
  return parse_expression(input, opt.input_base);
}

EvalOutput Engine::eval_tree(const Node* node, Environment& env, const Options& opt) const {
  EvalOutput out;
  try {
    Runner runner{env, opt};
    Value raw = runner.eval(node);
    // The tape, ans, and variables store this exact value. Programmer mode
    // masks it only when drawing the LCD, the base rows, and the bit grid
    // (format_programmer / word_view). shl, shr, and not still wrap, and only
    // in Programmer mode. ans inside Programmer is this exact number; the
    // masked view follows the word size selected right now, so BYTE shows
    // 300 as 44 and QWORD shows 300.
    out.truncated = programmer_fraction(raw, opt);
    out.value = raw;
    out.error_begin = runner.err_begin_;
    out.error_end = runner.err_end_;
  } catch (const CancelSignal&) {
    out.cancelled = true;
    out.value = Value::error("Cancelled");
  } catch (const Fail& e) {
    out.value = Value::error(e.what());
    out.incomplete = e.incomplete;
    out.error_begin = e.begin;
    out.error_end = e.end;
  } catch (const std::bad_alloc&) {
    out.value = Value::error("That number is too big to fit in memory");
  } catch (const std::exception& e) {
    out.value = Value::error(std::string("Couldn't finish that: ") + e.what());
  }
  if (!out.value.ok()) decorate_error(out, env);
  return out;
}

EvalOutput Engine::evaluate(const std::string& input, Environment& env, const Options& opt) const {
  ParseOutput parsed = parse_expression(trim_copy(input), opt.input_base);
  EvalOutput out;
  if (!parsed.root) {
    out.incomplete = parsed.incomplete;
    out.error_begin = parsed.error_begin;
    out.error_end = parsed.error_end;
    out.value = Value::error(parsed.error.empty() ? "Can't parse that" : parsed.error);
    decorate_error(out, env);
    return out;
  }
  return eval_tree(parsed.root.get(), env, opt);
}

EvalOutput Engine::preview(const std::string& input, const Environment& env, const Options& opt) const {
  Environment copy = env;
  return evaluate(input, copy, opt);
}

EvalOutput Engine::evaluate_with(const std::string& input, const Environment& env,
                                 const std::string& name, const Value& bound,
                                 const Options& opt) const {
  Environment copy = env;
  copy.vars[name] = bound;
  return evaluate(input, copy, opt);
}

WordView word_view(const Value& value, int bits, bool signed_mode) {
  WordView view;
  bits = clamp_bits(bits);
  mpz_class n;
  std::string err;
  if (!take_integer(value, n, err)) {
    view.error = err.empty() ? "Not an integer" : err;
    return view;
  }
  const mpz_class pattern = to_pattern(n, bits);
  const mpz_class shown = from_pattern(pattern, bits, signed_mode);
  const int hex_w = std::max(1, (bits + 3) / 4);
  const int oct_w = std::max(1, (bits + 2) / 3);
  view.ok = true;
  view.hex = upper_hex(pattern.get_str(16));
  if (static_cast<int>(view.hex.size()) < hex_w) {
    view.hex = std::string(static_cast<std::size_t>(hex_w - static_cast<int>(view.hex.size())), '0') + view.hex;
  }
  view.oct = pattern.get_str(8);
  if (static_cast<int>(view.oct.size()) < oct_w) {
    view.oct = std::string(static_cast<std::size_t>(oct_w - static_cast<int>(view.oct.size())), '0') + view.oct;
  }
  view.dec = shown.get_str(10);
  std::string bin = pattern.get_str(2);
  if (static_cast<int>(bin.size()) < bits) {
    bin = std::string(static_cast<std::size_t>(bits - static_cast<int>(bin.size())), '0') + bin;
  }
  view.bin = grouped_bin(bin);
  view.bits.assign(static_cast<std::size_t>(bits), 0);
  for (int i = 0; i < bits; ++i) {
    view.bits[static_cast<std::size_t>(i)] = mpz_tstbit(pattern.get_mpz_t(), i) ? 1 : 0;
  }
  return view;
}

std::string format_programmer(const Value& value, int base, int bits, bool signed_mode, bool group) {
  if (!value.ok()) return value.error();
  Options view_opt;
  view_opt.programmer = true;
  view_opt.word_bits = bits;
  view_opt.word_signed = signed_mode;
  const Value shown = mask_programmer(value, view_opt);
  const WordView view = word_view(shown.is_rational() ? shown : value, bits, signed_mode);
  if (!view.ok) return value.format(false, 20);
  auto trim0 = [](std::string text) {
    std::size_t i = 0;
    while (i + 1 < text.size() && text[i] == '0') ++i;
    return text.substr(i);
  };
  if (base == 16) return trim0(view.hex);
  if (base == 8) return trim0(view.oct);
  if (base == 2) {
    std::string raw;
    for (char c : view.bin) {
      if (c != ' ') raw.push_back(c);
    }
    raw = trim0(raw);
    std::string out;
    for (std::size_t i = 0; i < raw.size(); ++i) {
      if (i > 0 && (raw.size() - i) % 4 == 0) out.push_back(' ');
      out.push_back(raw[i]);
    }
    return out;
  }
  return group ? group_digits(view.dec) : view.dec;
}

Value call_named(const std::string& name, const std::vector<Value>& args, const Options& opt) {
  return call_func(name, args, opt);
}

Value constant_pi(const Options& opt) { return make_pi(opt); }

Value constant_e(const Options& opt) { return make_e(opt); }

std::string literal_for_bits(const std::vector<int>& bits_lsb, int base, bool signed_mode) {
  const int bits = clamp_bits(static_cast<int>(bits_lsb.size()));
  mpz_class pattern = 0;
  for (int i = 0; i < bits && i < static_cast<int>(bits_lsb.size()); ++i) {
    if (bits_lsb[static_cast<std::size_t>(i)]) {
      mpz_setbit(pattern.get_mpz_t(), static_cast<mp_bitcnt_t>(i));
    }
  }
  if (base == 16) return "0x" + upper_hex(pattern.get_str(16));
  if (base == 8) return "0o" + pattern.get_str(8);
  if (base == 2) return "0b" + pattern.get_str(2);
  return from_pattern(pattern, bits, signed_mode).get_str(10);
}

std::string programmer_copy_text(const Value& value, int base, int bits, bool signed_mode) {
  const WordView view = word_view(value, bits, signed_mode);
  if (!view.ok) return value.edit_text(false, 20);
  return literal_for_bits(view.bits, base, signed_mode);
}

}  // namespace lc

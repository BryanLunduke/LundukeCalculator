// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 LCOS <lcos@lunduke.com>

#include "value.hpp"

#include "date.hpp"

#include <algorithm>
#include <cmath>
#include <vector>

namespace lc {

namespace {

std::string z_str(const mpz_class& z) {
  return z.get_str();
}

mpz_class z_abs_num(const mpq_class& q) {
  mpz_class n;
  mpz_set(n.get_mpz_t(), q.get_num_mpz_t());
  if (n < 0) {
    n = -n;
  }
  return n;
}

mpz_class z_den(const mpq_class& q) {
  mpz_class d;
  mpz_set(d.get_mpz_t(), q.get_den_mpz_t());
  return d;
}

bool den_is_one(const mpq_class& q) {
  return mpz_cmp_ui(q.get_den_mpz_t(), 1) == 0;
}

std::string format_fraction(const mpq_class& q) {
  const bool neg = q < 0;
  const std::string num = z_str(z_abs_num(q));
  const std::string den = z_str(z_den(q));
  std::string out = num + "/" + den;
  if (neg) {
    out = "-" + out;
  }
  return out;
}

// Round the digit string (integer digits + fractional digits) up by one ulp
// of the last fractional place. Returns false if the carry overflows the
// integer string in a way the caller must still accept (it always succeeds).
void round_up_digits(std::string& ip, std::string& frac) {
  for (int i = static_cast<int>(frac.size()) - 1; i >= 0; --i) {
    if (frac[static_cast<std::size_t>(i)] < '9') {
      ++frac[static_cast<std::size_t>(i)];
      return;
    }
    frac[static_cast<std::size_t>(i)] = '0';
  }
  for (int i = static_cast<int>(ip.size()) - 1; i >= 0; --i) {
    if (ip[static_cast<std::size_t>(i)] < '9') {
      ++ip[static_cast<std::size_t>(i)];
      return;
    }
    ip[static_cast<std::size_t>(i)] = '0';
  }
  ip.insert(ip.begin(), '1');
}

struct DecOut {
  std::string text;
  bool exact = true;
};

// strip_zeros removes padding from an exact value (1.000e-80 becomes 1e-80).
// A rounded value keeps those zeros: 99.5 at 2 digits is 1.0e2, not 1e2.
std::string compact_scientific(mpfr_srcptr x, int digits, bool strip_zeros) {
  std::string s = format_real(x, digits);
  if (!strip_zeros) return s;
  const auto epos = s.find('e');
  if (epos == std::string::npos) return s;
  std::string man = s.substr(0, epos);
  const std::string exp = s.substr(epos);
  const auto dot = man.find('.');
  if (dot != std::string::npos) {
    while (man.size() > dot + 1 && man.back() == '0') man.pop_back();
    if (!man.empty() && man.back() == '.') man.pop_back();
  }
  return man + exp;
}

bool displayed_equals_q(const std::string& shown, const mpq_class& q) {
  // Compare as decimals. A binary mpfr of "1.000e-80" is not bit-identical
  // to the rational 10^-80, even when the digits are exact.
  std::string s = shown;
  if (!s.empty() && s[0] == '+') s.erase(s.begin());
  bool neg = false;
  if (!s.empty() && s[0] == '-') {
    neg = true;
    s.erase(s.begin());
  }
  const auto epos = s.find('e');
  std::string man = epos == std::string::npos ? s : s.substr(0, epos);
  long exp = 0;
  if (epos != std::string::npos) {
    try {
      exp = std::stol(s.substr(epos + 1));
    } catch (const std::exception&) {
      return false;
    }
  }
  const auto dot = man.find('.');
  int frac = 0;
  if (dot != std::string::npos) {
    frac = static_cast<int>(man.size() - dot - 1);
    man.erase(dot, 1);
  }
  if (man.empty() || man.find_first_not_of("0123456789") != std::string::npos) return false;
  mpz_class digits;
  if (mpz_set_str(digits.get_mpz_t(), man.c_str(), 10) != 0) return false;
  if (neg) digits = -digits;
  mpq_class shown_q = digits;
  const long shift = exp - frac;
  if (shift > 0) {
    mpz_class scale;
    mpz_ui_pow_ui(scale.get_mpz_t(), 10, static_cast<unsigned long>(shift));
    shown_q *= scale;
  } else if (shift < 0) {
    if (-shift > 10000000L) return false;
    mpz_class scale;
    mpz_ui_pow_ui(scale.get_mpz_t(), 10, static_cast<unsigned long>(-shift));
    shown_q /= mpq_class(scale);
  }
  shown_q.canonicalize();
  mpq_class want = q;
  want.canonicalize();
  return shown_q == want;
}

int significant_digits(const std::string& ip, const std::string& frac) {
  int n = 0;
  bool saw = false;
  for (char c : ip) {
    if (c != '0') saw = true;
    if (saw) ++n;
  }
  if (!saw) {
    for (char c : frac) {
      if (!saw) {
        if (c == '0') continue;
        saw = true;
      }
      if (saw) ++n;
    }
    return n;
  }
  return n + static_cast<int>(frac.size());
}

DecOut format_decimal(const mpq_class& q_in, int sig) {
  DecOut out;
  if (sig < 1) {
    sig = 1;
  }
  if (sig > 1000000) {
    sig = 1000000;
  }
  const bool neg = q_in < 0;
  mpq_class q = neg ? -q_in : q_in;
  q.canonicalize();

  mpz_class num = z_abs_num(q);
  mpz_class den = z_den(q);
  mpz_class ip = num / den;
  mpz_class rem = num % den;
  std::string ip_s = z_str(ip);

  if (rem == 0) {
    out.exact = true;
    out.text = (neg && ip != 0) ? "-" + ip_s : ip_s;
    return out;
  }

  auto as_scientific = [&]() {
    const int bits = sig * 4 + 128;
    mpfr_t tmp;
    mpfr_init2(tmp, bits);
    mpfr_set_q(tmp, q_in.get_mpq_t(), MPFR_RNDN);
    const std::string full = compact_scientific(tmp, sig, false);
    out.exact = displayed_equals_q(full, q_in);
    out.text = out.exact ? compact_scientific(tmp, sig, true) : full + "…";
    mpfr_clear(tmp);
  };
  // Fixed point only inside the 20-digit window. Smaller values use scientific
  // notation, the same shape as format_real, instead of a run of zeros.
  if (q < mpq_class(1, 1000000)) {
    as_scientific();
    return out;
  }
  if (ip != 0 && static_cast<int>(ip_s.size()) > sig) {
    as_scientific();
    return out;
  }

  std::string frac;
  int sig_count = (ip != 0) ? static_cast<int>(ip_s.size()) : 0;
  bool saw = ip != 0;
  int round_digit = -1;
  // At most a handful of leading zeros: anything smaller already went scientific.
  const int kHardCap = sig + 8;
  int guard = 0;
  while (rem != 0 && guard < kHardCap) {
    ++guard;
    rem *= 10;
    mpz_class digit = rem / den;
    rem %= den;
    const int d = static_cast<int>(digit.get_si());
    if (!saw) {
      if (d == 0) {
        frac.push_back('0');
        continue;
      }
      saw = true;
    }
    if (sig_count >= sig) {
      round_digit = d;
      break;
    }
    frac.push_back(static_cast<char>('0' + d));
    ++sig_count;
    if (rem == 0) {
      break;
    }
  }

  out.exact = (rem == 0 && round_digit < 0);
  if (!out.exact && round_digit < 0) {
    out.exact = rem == 0;
  }
  if (!out.exact && round_digit >= 5) {
    round_up_digits(ip_s, frac);
  }
  // A carry that creates an extra integer digit leaves fractional zeros.
  // Keep exactly `sig` significant digits and do not pretend there are more.
  bool normalized = false;
  if (!out.exact && significant_digits(ip_s, frac) > sig) {
    while (!frac.empty() && frac.back() == '0' && significant_digits(ip_s, frac) > sig) {
      frac.pop_back();
    }
    if (significant_digits(ip_s, frac) > sig) {
      as_scientific();
      return out;
    }
    normalized = true;
  }
  if (out.exact && !normalized) {
    while (!frac.empty() && frac.back() == '0') {
      frac.pop_back();
    }
  }

  std::string text = ip_s;
  if (!frac.empty()) {
    text += ".";
    text += frac;
  }
  // Every inexact display carries the ellipsis, including a carry to 10 or 1.0e2.
  // Copy looks for that mark and returns the exact literal.
  if (!out.exact) {
    text += "…";
  }
  if (neg && text != "0") {
    text = "-" + text;
  }
  out.text = text;
  return out;
}

std::string join_parts(const std::vector<std::string>& parts) {
  std::string out;
  for (std::size_t i = 0; i < parts.size(); ++i) {
    if (i) {
      out += " ";
    }
    out += parts[i];
  }
  return out;
}

std::string format_duration(const mpq_class& seconds_in, int digits) {
  const bool neg = seconds_in < 0;
  mpq_class seconds = neg ? mpq_class(-seconds_in) : seconds_in;
  seconds.canonicalize();
  mpz_class whole;
  mpz_set(whole.get_mpz_t(), seconds.get_num_mpz_t());
  mpz_tdiv_q(whole.get_mpz_t(), seconds.get_num_mpz_t(), seconds.get_den_mpz_t());
  mpq_class frac = seconds - mpq_class(whole);
  frac.canonicalize();

  const mpz_class day = 86400;
  const mpz_class hour = 3600;
  const mpz_class minute = 60;
  mpz_class days = whole / day;
  whole %= day;
  mpz_class hours = whole / hour;
  whole %= hour;
  mpz_class mins = whole / minute;
  mpz_class secs = whole % minute;

  std::vector<std::string> parts;
  if (days != 0) {
    parts.push_back(z_str(days) + "d");
  }
  if (hours != 0) {
    parts.push_back(z_str(hours) + "h");
  }
  if (mins != 0) {
    parts.push_back(z_str(mins) + "m");
  }
  if (secs != 0 || frac != 0 || parts.empty()) {
    std::string s = z_str(secs);
    if (frac != 0) {
      DecOut fd = format_decimal(frac, std::max(digits, 8));
      std::string ftxt = fd.text;
      const auto dots = ftxt.find('.');
      if (dots != std::string::npos) {
        s += ftxt.substr(dots);
      }
    }
    parts.push_back(s + "s");
  }
  std::string out = join_parts(parts);
  if (neg) {
    out = "-" + out;
  }
  return out;
}

mpq_class inch_meters() {
  return q_make(127, 5000);
}

std::string format_feet_inches(const mpq_class& meters, bool fraction, int digits) {
  mpq_class inches = meters / inch_meters();
  inches.canonicalize();
  const bool neg = inches < 0;
  if (neg) {
    inches = -inches;
  }
  if (!den_is_one(inches)) {
    Value tmp = Value::rational(neg ? mpq_class(-inches) : inches);
    std::string n = tmp.format(fraction, digits);
    return n + " in";
  }
  mpz_class in_abs;
  mpz_set(in_abs.get_mpz_t(), inches.get_num_mpz_t());
  if (in_abs == 0) {
    return neg ? "-0 ft" : "0 ft";
  }
  mpz_class ft = in_abs / 12;
  mpz_class rem = in_abs % 12;
  std::string body;
  if (ft != 0 && rem != 0) {
    body = z_str(ft) + " ft " + z_str(rem) + " in";
  } else if (ft != 0) {
    body = z_str(ft) + " ft";
  } else {
    body = z_str(rem) + " in";
  }
  if (neg) {
    body = "-" + body;
  }
  return body;
}

std::string format_days(const mpq_class& days, bool fraction, int digits) {
  Value tmp = Value::rational(days);
  const std::string n = tmp.format(fraction, digits);
  bool one = false;
  if (den_is_one(days)) {
    mpz_class num;
    mpz_set(num.get_mpz_t(), days.get_num_mpz_t());
    one = (num == 1 || num == -1);
  }
  return n + (one ? " day" : " days");
}

}  // namespace

RealBuf::RealBuf(mpfr_prec_t prec) {
  if (prec < 32) {
    prec = 32;
  }
  mpfr_init2(x, prec);
  mpfr_set_zero(x, 1);
}

RealBuf::RealBuf(const RealBuf& o) {
  mpfr_init2(x, mpfr_get_prec(o.x));
  mpfr_set(x, o.x, MPFR_RNDN);
}

RealBuf& RealBuf::operator=(const RealBuf& o) {
  if (this != &o) {
    mpfr_set_prec(x, mpfr_get_prec(o.x));
    mpfr_set(x, o.x, MPFR_RNDN);
  }
  return *this;
}

RealBuf::RealBuf(RealBuf&& o) noexcept {
  mpfr_init2(x, 32);
  mpfr_swap(x, o.x);
}

RealBuf& RealBuf::operator=(RealBuf&& o) noexcept {
  if (this != &o) {
    mpfr_swap(x, o.x);
  }
  return *this;
}

RealBuf::~RealBuf() {
  mpfr_clear(x);
}

mpq_class q_make(long num, long den) {
  mpz_class a;
  mpz_class b;
  mpz_set_si(a.get_mpz_t(), num);
  mpz_set_si(b.get_mpz_t(), den == 0 ? 1 : den);
  mpq_class q(a, b);
  q.canonicalize();
  return q;
}

mpz_class z_pow_ui(unsigned long base, unsigned long exp) {
  mpz_class z;
  mpz_ui_pow_ui(z.get_mpz_t(), base, exp);
  return z;
}

std::string format_real(mpfr_srcptr x, int digits) {
  if (!mpfr_number_p(x)) {
    return "Not a real number";
  }
  if (mpfr_zero_p(x)) {
    return "0";
  }
  if (digits < 1) {
    digits = 1;
  }
  if (digits > 1000000) {
    digits = 1000000;
  }
  mpfr_exp_t exp = 0;
  char* raw = mpfr_get_str(nullptr, &exp, 10, static_cast<size_t>(digits), x, MPFR_RNDN);
  if (!raw) {
    return "Can't format that number";
  }
  const bool neg = raw[0] == '-';
  const char* d = raw + (neg ? 1 : 0);
  const int n = digits;
  std::string out;
  const bool scientific = exp > n || exp < -5;
  if (scientific) {
    out.push_back(d[0]);
    if (n > 1) {
      out.push_back('.');
      out.append(d + 1, d + n);
    }
    out.push_back('e');
    out += std::to_string(static_cast<long>(exp) - 1);
  } else if (exp <= 0) {
    out = "0.";
    for (mpfr_exp_t i = 0; i < -exp; ++i) {
      out.push_back('0');
    }
    out.append(d, d + n);
  } else if (exp >= n) {
    out.append(d, d + n);
    for (mpfr_exp_t i = n; i < exp; ++i) {
      out.push_back('0');
    }
  } else {
    out.append(d, d + exp);
    out.push_back('.');
    out.append(d + exp, d + n);
  }
  mpfr_free_str(raw);
  if (neg) {
    out = "-" + out;
  }
  return out;
}

Value::Value() : unit_factor(1), unit_offset(0), meter_coef(0) {}

void Value::copy_from(const Value& o) {
  kind_ = o.kind_;
  q_ = o.q_;
  error_ = o.error_;
  dim = o.dim;
  unit_factor = o.unit_factor;
  unit_offset = o.unit_offset;
  unit_symbol = o.unit_symbol;
  unit_locked = o.unit_locked;
  affine = o.affine;
  temp_delta = o.temp_delta;
  is_percent = o.is_percent;
  is_date = o.is_date;
  is_day_count = o.is_day_count;
  ambiguous_meter = o.ambiguous_meter;
  customary = o.customary;
  hourish = o.hourish;
  pure_calendar = o.pure_calendar;
  calendar_months = o.calendar_months;
  meter_coef = o.meter_coef;
  unit_inverse = o.unit_inverse;
  if (o.real_) {
    real_.reset(new RealBuf(*o.real_));
  } else {
    real_.reset();
  }
}

Value::Value(const Value& o) : Value() {
  copy_from(o);
}

Value& Value::operator=(const Value& o) {
  if (this != &o) {
    copy_from(o);
  }
  return *this;
}

Value::Value(Value&& o) noexcept : Value() {
  *this = std::move(o);
}

Value& Value::operator=(Value&& o) noexcept {
  if (this != &o) {
    kind_ = o.kind_;
    q_ = std::move(o.q_);
    error_ = std::move(o.error_);
    dim = o.dim;
    unit_factor = std::move(o.unit_factor);
    unit_offset = std::move(o.unit_offset);
    unit_symbol = std::move(o.unit_symbol);
    unit_locked = o.unit_locked;
    affine = o.affine;
    temp_delta = o.temp_delta;
    is_percent = o.is_percent;
    is_date = o.is_date;
    is_day_count = o.is_day_count;
    ambiguous_meter = o.ambiguous_meter;
    customary = o.customary;
    hourish = o.hourish;
    pure_calendar = o.pure_calendar;
    calendar_months = o.calendar_months;
    meter_coef = std::move(o.meter_coef);
    unit_inverse = o.unit_inverse;
    real_ = std::move(o.real_);
    o.kind_ = Kind::Empty;
  }
  return *this;
}

Value Value::rational(const mpq_class& q) {
  Value v;
  v.kind_ = Kind::Rational;
  v.q_ = q;
  v.q_.canonicalize();
  v.unit_factor = 1;
  return v;
}

Value Value::real(std::unique_ptr<RealBuf> r) {
  Value v;
  v.kind_ = Kind::Real;
  v.real_ = std::move(r);
  v.unit_factor = 1;
  return v;
}

Value Value::error(const std::string& message) {
  Value v;
  v.kind_ = Kind::Error;
  v.error_ = message;
  return v;
}

bool Value::ok() const {
  return kind_ == Kind::Rational || kind_ == Kind::Real;
}

bool Value::is_rational() const {
  return kind_ == Kind::Rational;
}

bool Value::is_real() const {
  return kind_ == Kind::Real;
}

bool Value::dimensionless() const {
  return dim.none() && !affine && !temp_delta && !is_date;
}

mpfr_srcptr Value::real_ptr() const {
  if (!real_) {
    return nullptr;
  }
  return real_->x;
}

bool Value::try_si(mpq_class& out) const {
  if (kind_ != Kind::Rational) {
    return false;
  }
  out = q_;
  return true;
}

bool Value::try_shown(mpq_class& out) const {
  if (kind_ != Kind::Rational) {
    return false;
  }
  if (unit_inverse) {
    mpq_class denom = q_ * unit_factor;
    denom.canonicalize();
    if (denom == 0) {
      return false;
    }
    out = q_make(1, 1) / denom;
    out.canonicalize();
    return true;
  }
  out = q_;
  if (unit_offset != 0) {
    out -= unit_offset;
  }
  if (unit_factor != 1) {
    if (unit_factor == 0) {
      return false;
    }
    out /= unit_factor;
  }
  out.canonicalize();
  return true;
}

std::string Value::format(bool fraction, int digits) const {
  if (kind_ == Kind::Error) {
    return error_;
  }
  if (kind_ == Kind::Empty) {
    return "";
  }
  if (digits < 1) {
    digits = 1;
  }

  if (is_percent && kind_ == Kind::Rational) {
    mpq_class shown = q_ * 100;
    shown.canonicalize();
    Value tmp = Value::rational(shown);
    return tmp.format(fraction, digits) + "%";
  }

  if (is_date && kind_ == Kind::Rational && den_is_one(q_)) {
    long day = 0;
    if (mpz_fits_slong_p(q_.get_num_mpz_t())) {
      day = mpz_get_si(q_.get_num_mpz_t());
      if (!calendar_serial_ok(day)) {
        return "That date is outside the calendar this calculator can show";
      }
      int y = 0;
      int m = 0;
      int d = 0;
      civil_from_days(day, y, m, d);
      return format_ymd(y, m, d);
    }
  }

  if (is_day_count && kind_ == Kind::Rational) {
    return format_days(q_, fraction, digits);
  }

  auto with_symbol = [&](const std::string& number) {
    if (unit_symbol.empty()) {
      return number;
    }
    return number + " " + unit_symbol;
  };

  if (kind_ == Kind::Rational) {
    if (!unit_symbol.empty()) {
      mpq_class shown;
      if (!try_shown(shown)) {
        return "Can't show that unit";
      }
      Value bare = Value::rational(shown);
      return with_symbol(bare.format(fraction, digits));
    }
    if (customary && dim.length_only()) {
      return format_feet_inches(q_, fraction, digits);
    }
    if (dim.time_only() && !affine && !temp_delta) {
      return format_duration(q_, digits);
    }
    if (fraction && !den_is_one(q_)) {
      return format_fraction(q_);
    }
    if (den_is_one(q_)) {
      const bool neg = q_ < 0;
      std::string s = z_str(z_abs_num(q_));
      if (neg && s != "0") {
        s = "-" + s;
      }
      return s;
    }
    return format_decimal(q_, digits).text;
  }

  // Real magnitude, possibly with a unit.
  mpfr_prec_t prec = mpfr_get_prec(real_->x);
  mpfr_t shown;
  mpfr_init2(shown, prec);
  mpfr_set(shown, real_->x, MPFR_RNDN);
  if (unit_offset != 0) {
    mpfr_sub_q(shown, shown, unit_offset.get_mpq_t(), MPFR_RNDN);
  }
  if (unit_factor != 1) {
    mpfr_div_q(shown, shown, unit_factor.get_mpq_t(), MPFR_RNDN);
  }
  std::string number = format_real(shown, digits);
  mpfr_clear(shown);
  if (!unit_symbol.empty()) {
    return with_symbol(number);
  }
  return number;
}

namespace {

bool den_only_2_and_5(mpz_class den, int& places) {
  places = 0;
  int twos = 0;
  int fives = 0;
  if (den <= 0) return false;
  while (den % 2 == 0) {
    den /= 2;
    ++twos;
  }
  while (den % 5 == 0) {
    den /= 5;
    ++fives;
  }
  if (den != 1) return false;
  places = twos > fives ? twos : fives;
  return true;
}

std::string exact_literal(const mpq_class& q_in) {
  mpq_class q = q_in;
  q.canonicalize();
  if (mpz_cmp_ui(q.get_den_mpz_t(), 1) == 0) {
    mpz_class n;
    mpz_set(n.get_mpz_t(), q.get_num_mpz_t());
    return n.get_str();
  }
  int places = 0;
  mpz_class den;
  mpz_set(den.get_mpz_t(), q.get_den_mpz_t());
  if (den_only_2_and_5(den, places) && places <= 100) {
    const bool neg = q < 0;
    mpq_class mag = neg ? mpq_class(-q) : q;
    mpz_class scale;
    mpz_ui_pow_ui(scale.get_mpz_t(), 10, static_cast<unsigned long>(places));
    mpq_class scaled = mag * mpq_class(scale);
    scaled.canonicalize();
    mpz_class digits;
    mpz_set(digits.get_mpz_t(), scaled.get_num_mpz_t());
    std::string s = digits.get_str();
    if (static_cast<int>(s.size()) <= places) {
      s = std::string(static_cast<std::size_t>(places + 1 - static_cast<int>(s.size())), '0') + s;
    }
    std::string out = s.substr(0, s.size() - static_cast<std::size_t>(places));
    out.push_back('.');
    out += s.substr(s.size() - static_cast<std::size_t>(places));
    if (neg) out = "-" + out;
    return out;
  }
  const bool neg = q < 0;
  mpz_class num;
  mpz_set(num.get_mpz_t(), q.get_num_mpz_t());
  if (neg) num = -num;
  mpz_class d;
  mpz_set(d.get_mpz_t(), q.get_den_mpz_t());
  std::string out = num.get_str() + "/" + d.get_str();
  if (neg) out = "-" + out;
  return out;
}

}  // namespace

std::string group_digits(const std::string& text) {
  if (text.empty()) return text;
  std::size_t i = 0;
  if (text[i] == '-' || text[i] == '+') ++i;
  const std::size_t int_begin = i;
  if (i >= text.size() || text[i] < '0' || text[i] > '9') return text;
  while (i < text.size() && text[i] >= '0' && text[i] <= '9') ++i;
  const std::size_t int_end = i;
  if (int_end - int_begin <= 3) return text;
  if (i < text.size() && text[i] == '/') return text;
  if (i < text.size() && text[i] != '.' && text[i] != ' ') return text;
  if (i < text.size() && text[i] == '.') {
    ++i;
    if (i >= text.size() || text[i] < '0' || text[i] > '9') return text;
    while (i < text.size() && text[i] >= '0' && text[i] <= '9') ++i;
  }
  if (i < text.size() && text[i] != ' ') return text;
  std::string grouped;
  grouped.reserve(text.size() + 8);
  if (int_begin > 0) grouped.append(text, 0, int_begin);
  const std::size_t n = int_end - int_begin;
  for (std::size_t k = 0; k < n; ++k) {
    if (k > 0 && (n - k) % 3 == 0) grouped.push_back(',');
    grouped.push_back(text[int_begin + k]);
  }
  grouped.append(text, int_end, std::string::npos);
  return grouped;
}

std::string Value::edit_text(bool fraction, int digits) const {
  if (kind_ != Kind::Rational && kind_ != Kind::Real) {
    return format(fraction, digits);
  }
  if (kind_ == Kind::Real || is_date || is_day_count) {
    return format(fraction, digits);
  }
  const std::string shown = format(fraction, digits);
  if (shown.find("…") == std::string::npos) {
    return shown;
  }
  if (is_percent) {
    mpq_class pct = q_ * 100;
    pct.canonicalize();
    return exact_literal(pct) + "%";
  }
  mpq_class coef;
  if (!try_shown(coef)) {
    return exact_literal(q_);
  }
  const std::string lit = exact_literal(coef);
  if (!unit_symbol.empty()) {
    return lit + " " + unit_symbol;
  }
  if (dim.time_only()) {
    return exact_literal(q_) + " s";
  }
  if (customary && dim.length_only()) {
    return exact_literal(q_ / q_make(127, 5000)) + " in";
  }
  return lit;
}

}  // namespace lc

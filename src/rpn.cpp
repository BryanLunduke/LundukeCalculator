// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 LCOS <lcos@lunduke.com>

#include "rpn.hpp"

#include "paste.hpp"
#include "text.hpp"

#include <mpfr.h>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <sstream>

namespace lc {

namespace {

Value zero() { return Value::rational(0); }

std::unique_ptr<RealBuf> as_real_buf(const Value& v, int digits) {
  mpfr_prec_t prec = static_cast<mpfr_prec_t>(std::max(64.0, digits * 3.321928094887362 + 80.0));
  auto buf = std::make_unique<RealBuf>(prec);
  if (v.is_real()) {
    mpfr_set(buf->x, v.real_ptr(), MPFR_RNDN);
  } else if (v.is_rational()) {
    mpfr_set_q(buf->x, v.q().get_mpq_t(), MPFR_RNDN);
  } else {
    mpfr_set_ui(buf->x, 0, MPFR_RNDN);
  }
  return buf;
}

// Half-away-from-zero, matching FIX: a discarded 5 or more rounds up.
std::string round_digit_string(std::string digits, int keep, bool& carry_out) {
  carry_out = false;
  if (keep < 1) keep = 1;
  while (static_cast<int>(digits.size()) < keep + 1) digits.push_back('0');
  std::string kept = digits.substr(0, static_cast<std::size_t>(keep));
  if (digits[static_cast<std::size_t>(keep)] < '5') return kept;
  int i = keep - 1;
  while (i >= 0 && kept[static_cast<std::size_t>(i)] == '9') {
    kept[static_cast<std::size_t>(i)] = '0';
    --i;
  }
  if (i >= 0) {
    kept[static_cast<std::size_t>(i)] = static_cast<char>(kept[static_cast<std::size_t>(i)] + 1);
    return kept;
  }
  kept.insert(kept.begin(), '1');
  carry_out = true;
  return kept;
}

std::string sci_from_mpfr(mpfr_srcptr x, int places, bool engineering) {
  if (!mpfr_number_p(x)) return "Not a real number";
  if (places < 0) places = 0;
  if (mpfr_zero_p(x)) {
    if (places <= 0) return "0";
    return std::string("0.") + std::string(static_cast<std::size_t>(places), '0');
  }
  // Extra digits so the rounding decision is not taken from a pre-rounded tail.
  const int want = std::max(24, places + 16);
  mpfr_exp_t exp10 = 0;
  char* raw = mpfr_get_str(nullptr, &exp10, 10, static_cast<size_t>(want), x, MPFR_RNDN);
  if (!raw) return "Can't format that number";
  const bool neg = raw[0] == '-';
  std::string digits_s = raw + (neg ? 1 : 0);
  mpfr_free_str(raw);
  while (static_cast<int>(digits_s.size()) < want) digits_s.push_back('0');

  long exp = static_cast<long>(exp10) - 1;
  int lead = 1;
  if (engineering) {
    long adj = exp % 3;
    if (adj < 0) adj += 3;
    exp -= adj;
    lead = 1 + static_cast<int>(adj);
  }

  const int keep = lead + places;
  bool carry = false;
  std::string kept = round_digit_string(digits_s, keep, carry);
  if (carry) {
    if (engineering) {
      lead += 1;
      if (lead > 3) {
        exp += 3;
        lead = 1;
      }
    } else {
      exp += 1;
      lead = 1;
    }
    const std::size_t want_kept = static_cast<std::size_t>(lead + places);
    if (kept.size() > want_kept) kept.resize(want_kept);
    while (kept.size() < want_kept) kept.push_back('0');
  }

  std::string mant;
  mant.append(kept, 0, static_cast<std::size_t>(lead));
  if (places > 0) {
    mant.push_back('.');
    mant.append(kept, static_cast<std::size_t>(lead), static_cast<std::size_t>(places));
  }
  return (neg ? "-" : "") + mant + "e" + std::to_string(exp);
}

int visible_width(const std::string& text) {
  int n = 0;
  for (unsigned char c : text) {
    if (c == ',') continue;
    ++n;
  }
  return n;
}

std::string compact_sci_fallback(const Value& value, int digits) {
  auto real = as_real_buf(value, std::max(digits, 16));
  const int places = 6;
  std::string sci = sci_from_mpfr(real->x, places, false);
  const auto epos = sci.find('e');
  if (epos == std::string::npos) return sci;
  std::string mant = sci.substr(0, epos);
  const std::string exp = sci.substr(epos);
  const auto dot = mant.find('.');
  if (dot != std::string::npos) {
    while (mant.size() > dot + 1 && mant.back() == '0') mant.pop_back();
    if (!mant.empty() && mant.back() == '.') mant.pop_back();
  }
  return mant + exp;
}

std::string fix_from_mpfr(mpfr_srcptr x, int places) {
  if (!mpfr_number_p(x)) return "Not a real number";
  if (places < 0) places = 0;
  mpfr_t rounded;
  mpfr_init2(rounded, mpfr_get_prec(x));
  mpfr_set(rounded, x, MPFR_RNDN);
  // Format with enough digits, then trim/pad to `places` after the point.
  const int want = std::max(1, places + 12);
  std::string raw = format_real(rounded, want);
  mpfr_clear(rounded);
  if (raw.find('e') != std::string::npos || raw.find('E') != std::string::npos) {
    return sci_from_mpfr(x, places, false);
  }
  const bool neg = !raw.empty() && raw[0] == '-';
  std::string body = neg ? raw.substr(1) : raw;
  auto dot = body.find('.');
  std::string ip = dot == std::string::npos ? body : body.substr(0, dot);
  std::string fp = dot == std::string::npos ? "" : body.substr(dot + 1);
  if (static_cast<int>(fp.size()) > places) {
    // Round the remaining tail.
    const bool up = fp[static_cast<std::size_t>(places)] >= '5';
    fp = fp.substr(0, static_cast<std::size_t>(places));
    if (up) {
      int i = places - 1;
      bool carry = true;
      while (carry && i >= 0) {
        if (fp[static_cast<std::size_t>(i)] == '9') {
          fp[static_cast<std::size_t>(i)] = '0';
        } else {
          fp[static_cast<std::size_t>(i)] = static_cast<char>(fp[static_cast<std::size_t>(i)] + 1);
          carry = false;
        }
        --i;
      }
      if (carry) {
        mpz_class n(ip);
        n += 1;
        ip = n.get_str();
      }
    }
  }
  while (static_cast<int>(fp.size()) < places) fp.push_back('0');
  std::string out = (neg && !(ip == "0" && fp.find_first_not_of('0') == std::string::npos) ? "-" : "") + ip;
  if (places > 0) out += "." + fp;
  return out;
}

}  // namespace

std::string format_rpn_number(const Value& value, DisplayFormat format, int places, int digits, bool fraction) {
  if (!value.ok()) return value.error();
  if (format == DisplayFormat::Normal) {
    const std::string shown = value.format(fraction, digits);
    // The 4-line glass cannot hold a long Normal integer such as 10^80.
    if (visible_width(shown) > 12) return compact_sci_fallback(value, digits);
    return shown;
  }
  if (places < 0) places = 0;
  if (places > 16) places = 16;
  auto real = as_real_buf(value, std::max(digits, places + 8));
  if (format == DisplayFormat::Fix) return fix_from_mpfr(real->x, places);
  if (format == DisplayFormat::Sci) return sci_from_mpfr(real->x, places, false);
  return sci_from_mpfr(real->x, places, true);
}

RpnEngine::RpnEngine() { ensure_classic(); }

void RpnEngine::ensure_classic() {
  if (mode_ != StackMode::Classic4) return;
  while (stack_.size() < 4) stack_.push_back(zero());
  if (stack_.size() > 4) stack_.resize(4);
}

void RpnEngine::set_options(const Options& opt) { opt_ = opt; }

void RpnEngine::set_stack_mode(StackMode mode) {
  if (mode_ == mode) return;
  finish_entry();
  mode_ = mode;
  if (mode_ == StackMode::Classic4) {
    if (stack_.size() > 4) stack_.erase(stack_.begin() + 4, stack_.end());
    filled_ = std::min(4, std::max(1, static_cast<int>(stack_.size())));
    ensure_classic();
  } else {
    // Keep every entered Classic level, including a typed 0, and drop only
    // the unused padding zeros that fill T/Z/Y on a 4-level stack.
    if (filled_ < 1) filled_ = 1;
    if (filled_ > 4) filled_ = 4;
    if (static_cast<int>(stack_.size()) > filled_) stack_.resize(static_cast<std::size_t>(filled_));
    if (stack_.empty()) stack_.push_back(zero());
    filled_ = static_cast<int>(stack_.size());
  }
}

void RpnEngine::set_format(DisplayFormat format, int places) {
  format_ = format;
  places_ = places < 0 ? 0 : (places > 16 ? 16 : places);
}

const Value& RpnEngine::x() const {
  static const Value kZero = Value::rational(0);
  if (stack_.empty()) return kZero;
  return stack_.front();
}

const Value& RpnEngine::y() const {
  static const Value kZero = Value::rational(0);
  if (stack_.size() < 2) return kZero;
  return stack_[1];
}

int RpnEngine::depth() const {
  if (mode_ == StackMode::Classic4) return 4;
  return static_cast<int>(stack_.size());
}

Value RpnEngine::get_level(int from_x) const {
  if (from_x < 0) return zero();
  if (from_x < static_cast<int>(stack_.size())) return stack_[static_cast<std::size_t>(from_x)];
  return zero();
}

void RpnEngine::set_x(const Value& v) {
  if (stack_.empty()) stack_.push_back(v);
  else stack_.front() = v;
}

RpnSnapshot RpnEngine::snapshot() const {
  RpnSnapshot s;
  s.stack = stack_;
  s.lastx = lastx_;
  s.has_lastx = has_lastx_;
  s.lift_enabled = lift_;
  s.entering = entering_;
  s.entry = entry_;
  s.error = error_;
  s.error_text = error_text_;
  s.memory = memory_;
  s.memory_set = memory_set_;
  s.used = used_;
  s.filled = filled_;
  return s;
}

void RpnEngine::restore(const RpnSnapshot& snap) {
  stack_ = snap.stack;
  lastx_ = snap.lastx;
  has_lastx_ = snap.has_lastx;
  lift_ = snap.lift_enabled;
  entering_ = snap.entering;
  entry_ = snap.entry;
  error_ = snap.error;
  error_text_ = snap.error_text;
  memory_ = snap.memory;
  memory_set_ = snap.memory_set;
  used_ = snap.used;
  filled_ = snap.filled < 1 ? 1 : snap.filled;
  ensure_classic();
}

void RpnEngine::push_undo() {
  undo_.push_back(snapshot());
  if (undo_.size() > 200) undo_.erase(undo_.begin());
  redo_.clear();
}

bool RpnEngine::undo() {
  if (undo_.empty()) return false;
  redo_.push_back(snapshot());
  restore(undo_.back());
  undo_.pop_back();
  return true;
}

bool RpnEngine::redo() {
  if (redo_.empty()) return false;
  undo_.push_back(snapshot());
  restore(redo_.back());
  redo_.pop_back();
  return true;
}

void RpnEngine::clear_error() {
  error_ = false;
  error_text_.clear();
}

void RpnEngine::lift_stack() {
  if (mode_ == StackMode::Classic4) {
    ensure_classic();
    stack_[3] = stack_[2];
    stack_[2] = stack_[1];
    stack_[1] = stack_[0];
    if (used_ && filled_ < 4) ++filled_;
  } else {
    if (stack_.empty()) stack_.push_back(zero());
    // The first number replaces the empty 0. Later lifts grow the stack.
    if (!used_ && stack_.size() == 1) return;
    stack_.insert(stack_.begin(), stack_.front());
    filled_ = static_cast<int>(stack_.size());
  }
}

void RpnEngine::drop_stack() {
  if (mode_ == StackMode::Classic4) {
    ensure_classic();
    stack_[0] = stack_[1];
    stack_[1] = stack_[2];
    stack_[2] = stack_[3];
    // T replicates.
    if (filled_ > 1) --filled_;
  } else {
    if (stack_.size() > 1) stack_.erase(stack_.begin());
    else if (stack_.empty()) stack_.push_back(zero());
    else stack_.front() = zero();
    filled_ = static_cast<int>(stack_.size());
  }
}

Value RpnEngine::parse_entry() const {
  std::string text = entry_;
  if (text.empty() || text == "-" || text == "." || text == "-." || text == "+" ) return zero();
  if (!text.empty() && (text.back() == 'e' || text.back() == 'E')) text += "0";
  if (text.size() >= 2) {
    const char a = text[text.size() - 2];
    const char b = text.back();
    if ((a == 'e' || a == 'E') && (b == '+' || b == '-')) text += "0";
  }
  Engine engine;
  Environment env;
  EvalOutput out = engine.evaluate(text, env, opt_);
  if (out.value.ok()) return out.value;
  if (out.incomplete) return zero();
  return Value::error(out.value.error().empty() ? "Can't evaluate that" : out.value.error());
}

void RpnEngine::apply_parsed_entry() {
  const Value parsed = parse_entry();
  // Keep the last good X while the user is still typing. A finished entry
  // reports the error in finish_entry instead of committing 0.
  if (parsed.ok()) set_x(parsed);
}

bool RpnEngine::finish_entry() {
  if (!entering_) return !error_;
  const Value parsed = parse_entry();
  entering_ = false;
  entry_.clear();
  lift_ = true;
  if (!parsed.ok()) {
    error_ = true;
    error_text_ = parsed.error().empty() ? "Can't evaluate that" : parsed.error();
    return false;
  }
  set_x(parsed);
  used_ = true;
  return true;
}

bool RpnEngine::in_exponent() const {
  if (!entering_) return false;
  return entry_.find('e') != std::string::npos || entry_.find('E') != std::string::npos;
}

void RpnEngine::begin_entry_if_needed() {
  if (entering_) return;
  if (lift_) lift_stack();
  entering_ = true;
  entry_.clear();
  set_x(zero());
}

void RpnEngine::digit(char d) {
  if (d < '0' || d > '9') return;
  if (error_) {
    push_undo();
    clear_error();
  } else if (!entering_) {
    push_undo();
  }
  begin_entry_if_needed();
  if (entry_ == "0") entry_.clear();
  if (entry_ == "-0") entry_ = "-";
  entry_.push_back(d);
  apply_parsed_entry();
  used_ = true;
}

void RpnEngine::decimal() {
  if (error_) {
    push_undo();
    clear_error();
  } else if (!entering_) {
    push_undo();
  }
  begin_entry_if_needed();
  if (in_exponent()) return;
  if (entry_.find('.') != std::string::npos) return;
  if (entry_.empty() || entry_ == "-") entry_ += "0";
  entry_.push_back('.');
  apply_parsed_entry();
  used_ = true;
}

void RpnEngine::eex() {
  if (error_) {
    push_undo();
    clear_error();
  } else if (!entering_) {
    push_undo();
  }
  if (!entering_) {
    // Idle EEX starts a new mantissa of 1, honouring stack lift.
    begin_entry_if_needed();
    entry_ = "1";
    used_ = true;
  }
  if (in_exponent()) return;
  if (entry_.empty() || entry_ == "-") entry_ = (entry_ == "-" ? "-1" : "1");
  entry_.push_back('e');
  apply_parsed_entry();
  used_ = true;
}

void RpnEngine::chs() {
  if (error_) {
    push_undo();
    clear_error();
  }
  if (entering_) {
    if (in_exponent()) {
      auto pos = entry_.find('e');
      if (pos == std::string::npos) pos = entry_.find('E');
      if (pos != std::string::npos) {
        if (pos + 1 < entry_.size() && entry_[pos + 1] == '-') entry_.erase(pos + 1, 1);
        else if (pos + 1 < entry_.size() && entry_[pos + 1] == '+') entry_[pos + 1] = '-';
        else entry_.insert(pos + 1, 1, '-');
      }
    } else if (!entry_.empty() && entry_[0] == '-') {
      entry_.erase(entry_.begin());
    } else {
      entry_.insert(entry_.begin(), '-');
    }
    apply_parsed_entry();
    used_ = true;
    return;
  }
  push_undo();
  if (!finish_entry()) return;
  Value v = x();
  if (v.is_rational()) set_x(Value::rational(-v.q()));
  else if (v.is_real()) {
    auto buf = as_real_buf(v, opt_.digits);
    mpfr_neg(buf->x, buf->x, MPFR_RNDN);
    set_x(Value::real(std::move(buf)));
  }
  lift_ = true;
  used_ = true;
}

void RpnEngine::enter() {
  push_undo();
  clear_error();
  if (!finish_entry()) return;
  used_ = true;
  lift_stack();
  lift_ = false;
  entering_ = false;
  entry_.clear();
}

void RpnEngine::backspace() {
  if (error_) {
    clx();
    return;
  }
  if (entering_) {
    if (!entry_.empty()) entry_.pop_back();
    if (entry_.empty() || entry_ == "-") {
      set_x(zero());
      if (entry_ == "-") return;
      entering_ = false;
      entry_.clear();
      lift_ = false;
      return;
    }
    apply_parsed_entry();
    return;
  }
  clx();
}

void RpnEngine::clx() {
  push_undo();
  clear_error();
  entering_ = false;
  entry_.clear();
  set_x(zero());
  lift_ = false;
}

void RpnEngine::drop() {
  push_undo();
  clear_error();
  if (!finish_entry()) return;
  drop_stack();
  lift_ = true;
}

void RpnEngine::clst() {
  push_undo();
  clear_error();
  entering_ = false;
  entry_.clear();
  stack_.clear();
  if (mode_ == StackMode::Classic4) ensure_classic();
  else stack_.push_back(zero());
  lift_ = false;
  used_ = false;
  filled_ = 1;
}

void RpnEngine::swap_xy() {
  push_undo();
  clear_error();
  if (!finish_entry()) return;
  if (stack_.size() < 2) {
    if (mode_ == StackMode::Classic4) ensure_classic();
    else {
      while (stack_.size() < 2) stack_.push_back(zero());
    }
  }
  std::swap(stack_[0], stack_[1]);
  lift_ = true;
}

void RpnEngine::roll_down() {
  push_undo();
  clear_error();
  if (!finish_entry()) return;
  if (mode_ == StackMode::Classic4) {
    ensure_classic();
    const Value oldx = stack_[0];
    stack_[0] = stack_[1];
    stack_[1] = stack_[2];
    stack_[2] = stack_[3];
    stack_[3] = oldx;
  } else if (stack_.size() > 1) {
    const Value oldx = stack_.front();
    stack_.erase(stack_.begin());
    stack_.push_back(oldx);
  }
  lift_ = true;
}

void RpnEngine::roll_up() {
  push_undo();
  clear_error();
  if (!finish_entry()) return;
  if (mode_ == StackMode::Classic4) {
    ensure_classic();
    const Value oldt = stack_[3];
    stack_[3] = stack_[2];
    stack_[2] = stack_[1];
    stack_[1] = stack_[0];
    stack_[0] = oldt;
  } else if (stack_.size() > 1) {
    const Value top = stack_.back();
    stack_.pop_back();
    stack_.insert(stack_.begin(), top);
  }
  lift_ = true;
}

void RpnEngine::recall_lastx() {
  push_undo();
  clear_error();
  if (!finish_entry()) return;
  if (lift_) lift_stack();
  set_x(has_lastx_ ? lastx_ : zero());
  lift_ = true;
  used_ = true;
}

void RpnEngine::store() {
  push_undo();
  clear_error();
  if (!finish_entry()) return;
  memory_ = x();
  memory_set_ = true;
}

void RpnEngine::recall() {
  push_undo();
  clear_error();
  if (!finish_entry()) return;
  if (lift_) lift_stack();
  set_x(memory_set_ ? memory_ : zero());
  lift_ = true;
  used_ = true;
}

void RpnEngine::apply_unary_value(const Value& result, const Value& captured) {
  lastx_ = captured;
  has_lastx_ = true;
  if (!result.ok()) {
    error_ = true;
    error_text_ = result.error().empty() ? "Error" : result.error();
    set_x(captured);
    lift_ = true;
    return;
  }
  set_x(result);
  lift_ = true;
}

void RpnEngine::binary(char op) {
  push_undo();
  clear_error();
  if (!finish_entry()) return;
  const Value xv = x();
  const Value yv = y();
  Value result = zero();
  if (op == '+') result = add_values(yv, xv, opt_);
  else if (op == '-') result = sub_values(yv, xv, opt_);
  else if (op == '*') result = mul_values(yv, xv, opt_);
  else if (op == '/') result = div_values(yv, xv, opt_);
  else if (op == '^') result = pow_values(yv, xv, opt_);
  else return;
  if (!result.ok()) {
    error_ = true;
    error_text_ = result.error().empty() ? "Error" : result.error();
    // Stack stays as it was before the failed operation.
    lift_ = true;
    return;
  }
  lastx_ = xv;
  has_lastx_ = true;
  drop_stack();
  set_x(result);
  lift_ = true;
  used_ = true;
}

void RpnEngine::unary(const std::string& name) {
  push_undo();
  clear_error();
  if (!finish_entry()) return;
  const Value captured = x();
  Value result = captured;
  if (name == "inv") result = div_values(Value::rational(1), captured, opt_);
  else if (name == "sq") result = mul_values(captured, captured, opt_);
  else if (name == "sqrt") result = call_named("sqrt", {captured}, opt_);
  else if (name == "fact") result = call_named("fact", {captured}, opt_);
  else if (name == "pow10") result = pow_values(Value::rational(10), captured, opt_);
  else result = call_named(name, {captured}, opt_);
  apply_unary_value(result, captured);
  used_ = true;
}

void RpnEngine::push_pi() {
  push_undo();
  clear_error();
  if (!finish_entry()) return;
  if (lift_) lift_stack();
  set_x(constant_pi(opt_));
  lift_ = true;
  used_ = true;
}

void RpnEngine::push_e() {
  push_undo();
  clear_error();
  if (!finish_entry()) return;
  if (lift_) lift_stack();
  set_x(constant_e(opt_));
  lift_ = true;
  used_ = true;
}

void RpnEngine::percent() {
  push_undo();
  clear_error();
  if (!finish_entry()) return;
  const Value xv = x();
  const Value yv = y();
  lastx_ = xv;
  has_lastx_ = true;
  Value hundred = Value::rational(100);
  Value scaled = mul_values(yv, xv, opt_);
  Value result = div_values(scaled, hundred, opt_);
  if (!result.ok()) {
    error_ = true;
    error_text_ = result.error().empty() ? "Error" : result.error();
    set_x(xv);
    lift_ = true;
    return;
  }
  // HP % replaces X and leaves Y unchanged.
  set_x(result);
  lift_ = true;
  used_ = true;
}

void RpnEngine::paste_number(const std::string& text) {
  Engine engine;
  Environment env;
  EvalOutput out = engine.evaluate(fold_paste_padding(strip_utf8_bom(text)), env, opt_);
  if (!out.value.ok()) {
    entering_ = false;
    entry_.clear();
    error_ = true;
    error_text_ = out.value.error().empty() ? "Can't paste that" : out.value.error();
    return;
  }
  push_undo();
  clear_error();
  if (!finish_entry()) return;
  if (lift_) lift_stack();
  set_x(out.value);
  lift_ = true;
  used_ = true;
}

std::string RpnEngine::format_plain(const Value& value) const {
  return format_rpn_number(value, format_, places_, opt_.digits, opt_.fraction);
}

std::string RpnEngine::format_value(const Value& value) const { return format_plain(value); }

std::string RpnEngine::tape_x() const { return format_plain(x()); }

std::vector<std::string> RpnEngine::display_rows() const {
  std::vector<std::string> rows(4, "0");
  auto shown = [&](int from_x) {
    if (from_x == 0 && error_) return error_text_;
    if (from_x == 0 && entering_) return entry_.empty() ? std::string("0") : entry_;
    return format_plain(get_level(from_x));
  };
  // Top row is the deepest of the four visible levels.
  rows[0] = shown(3);
  rows[1] = shown(2);
  rows[2] = shown(1);
  rows[3] = shown(0);
  return rows;
}

}  // namespace lc

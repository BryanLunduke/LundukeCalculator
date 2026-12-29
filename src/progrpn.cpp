// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 LCOS <lcos@lunduke.com>

#include "progrpn.hpp"

#include "eval.hpp"
#include "paste.hpp"
#include "text.hpp"

#include <algorithm>
#include <cctype>

namespace lc {

namespace {

Value zero() { return Value::rational(0); }

int clamp_word(int bits) {
  if (bits == 8 || bits == 16 || bits == 32 || bits == 64) return bits;
  return 64;
}

int clamp_base(int base) {
  if (base == 2 || base == 8 || base == 10 || base == 16) return base;
  return 10;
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
  mpq_class q(from_pattern(pattern, bits, signed_mode));
  q.canonicalize();
  return Value::rational(q);
}

mpz_class value_integer(const Value& v) {
  if (!v.ok() || !v.is_rational()) return 0;
  mpz_class n;
  if (v.q().get_den() != 1) {
    mpz_tdiv_q(n.get_mpz_t(), v.q().get_num_mpz_t(), v.q().get_den_mpz_t());
  } else {
    mpz_set(n.get_mpz_t(), v.q().get_num_mpz_t());
  }
  return n;
}

std::string too_big_for_word(int bits, bool signed_mode) {
  return std::string("Too big for ") + std::to_string(bits) + "-bit " + (signed_mode ? "signed" : "unsigned");
}

bool paste_fits(const mpz_class& n, int bits, bool signed_mode, bool decimal) {
  if (n < 0) {
    if (!signed_mode) return false;
    mpz_class minv;
    mpz_ui_pow_ui(minv.get_mpz_t(), 2, static_cast<unsigned long>(bits - 1));
    minv = -minv;
    mpz_class maxv;
    mpz_ui_pow_ui(maxv.get_mpz_t(), 2, static_cast<unsigned long>(bits - 1));
    maxv -= 1;
    return n >= minv && n <= maxv;
  }
  if (signed_mode && decimal) {
    mpz_class maxv;
    mpz_ui_pow_ui(maxv.get_mpz_t(), 2, static_cast<unsigned long>(bits - 1));
    maxv -= 1;
    return n <= maxv;
  }
  return n <= bit_mask(bits);
}

}  // namespace

ProgRpnEngine::ProgRpnEngine() { ensure_classic(); }

void ProgRpnEngine::ensure_classic() {
  if (mode_ != StackMode::Classic4) return;
  while (stack_.size() < 4) stack_.push_back(zero());
  if (stack_.size() > 4) stack_.resize(4);
}

void ProgRpnEngine::set_stack_mode(StackMode mode) {
  if (mode_ == mode) return;
  finish_entry();
  mode_ = mode;
  if (mode_ == StackMode::Classic4) {
    if (stack_.size() > 4) stack_.erase(stack_.begin() + 4, stack_.end());
    filled_ = std::min(4, std::max(1, static_cast<int>(stack_.size())));
    ensure_classic();
  } else {
    if (filled_ < 1) filled_ = 1;
    if (filled_ > 4) filled_ = 4;
    if (static_cast<int>(stack_.size()) > filled_) stack_.resize(static_cast<std::size_t>(filled_));
    if (stack_.empty()) stack_.push_back(zero());
    filled_ = static_cast<int>(stack_.size());
  }
}

void ProgRpnEngine::mask_all() {
  for (Value& v : stack_) v = mask_value(v);
  lastx_ = mask_value(lastx_);
  memory_ = mask_value(memory_);
}

void ProgRpnEngine::set_width(int bits) {
  bits = clamp_word(bits);
  if (bits_ == bits) return;
  finish_entry();
  bits_ = bits;
  mask_all();
}

void ProgRpnEngine::set_signed(bool on) {
  if (signed_ == on) return;
  finish_entry();
  signed_ = on;
  mask_all();
}

void ProgRpnEngine::set_base(int base) {
  base = clamp_base(base);
  if (base_ == base) return;
  finish_entry();
  base_ = base;
}

const Value& ProgRpnEngine::x() const {
  static const Value kZero = Value::rational(0);
  if (stack_.empty()) return kZero;
  return stack_.front();
}

const Value& ProgRpnEngine::y() const {
  static const Value kZero = Value::rational(0);
  if (stack_.size() < 2) return kZero;
  return stack_[1];
}

int ProgRpnEngine::depth() const {
  if (mode_ == StackMode::Classic4) return 4;
  return static_cast<int>(stack_.size());
}

Value ProgRpnEngine::get_level(int from_x) const {
  if (from_x < 0) return zero();
  if (from_x < static_cast<int>(stack_.size())) return stack_[static_cast<std::size_t>(from_x)];
  return zero();
}

void ProgRpnEngine::set_x(const Value& v) {
  const Value masked = mask_value(v);
  if (stack_.empty()) stack_.push_back(masked);
  else stack_.front() = masked;
}

mpz_class ProgRpnEngine::pattern_of(const Value& v) const { return to_pattern(value_integer(v), bits_); }

Value ProgRpnEngine::word_from_pattern(const mpz_class& pattern) const {
  return finish_bits(to_pattern(pattern, bits_), bits_, signed_);
}

Value ProgRpnEngine::mask_value(const Value& v) const {
  if (!v.ok()) return zero();
  return word_from_pattern(pattern_of(v));
}

std::uint64_t ProgRpnEngine::x_pattern() const {
  const mpz_class p = pattern_of(x());
  if (!mpz_fits_ulong_p(p.get_mpz_t()) && bits_ > 32) {
    std::uint64_t out = 0;
    for (int i = 0; i < bits_ && i < 64; ++i) {
      if (mpz_tstbit(p.get_mpz_t(), i)) out |= (std::uint64_t{1} << i);
    }
    return out;
  }
  return static_cast<std::uint64_t>(p.get_ui());
}

ProgRpnSnapshot ProgRpnEngine::snapshot() const {
  ProgRpnSnapshot s;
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
  s.bits = bits_;
  s.signed_mode = signed_;
  s.base = base_;
  return s;
}

void ProgRpnEngine::restore(const ProgRpnSnapshot& snap) {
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
  bits_ = clamp_word(snap.bits);
  signed_ = snap.signed_mode;
  base_ = clamp_base(snap.base);
  ensure_classic();
  mask_all();
}

void ProgRpnEngine::push_undo() {
  undo_.push_back(snapshot());
  if (undo_.size() > 200) undo_.erase(undo_.begin());
  redo_.clear();
}

bool ProgRpnEngine::undo() {
  if (undo_.empty()) return false;
  redo_.push_back(snapshot());
  restore(undo_.back());
  undo_.pop_back();
  return true;
}

bool ProgRpnEngine::redo() {
  if (redo_.empty()) return false;
  undo_.push_back(snapshot());
  restore(redo_.back());
  redo_.pop_back();
  return true;
}

void ProgRpnEngine::clear_error() {
  error_ = false;
  error_text_.clear();
}

void ProgRpnEngine::lift_stack() {
  if (mode_ == StackMode::Classic4) {
    ensure_classic();
    stack_[3] = stack_[2];
    stack_[2] = stack_[1];
    stack_[1] = stack_[0];
    if (used_ && filled_ < 4) ++filled_;
  } else {
    if (stack_.empty()) stack_.push_back(zero());
    if (!used_ && stack_.size() == 1) return;
    stack_.insert(stack_.begin(), stack_.front());
    filled_ = static_cast<int>(stack_.size());
  }
}

void ProgRpnEngine::drop_stack() {
  if (mode_ == StackMode::Classic4) {
    ensure_classic();
    stack_[0] = stack_[1];
    stack_[1] = stack_[2];
    stack_[2] = stack_[3];
    if (filled_ > 1) --filled_;
  } else {
    if (stack_.size() > 1) stack_.erase(stack_.begin());
    else if (stack_.empty()) stack_.push_back(zero());
    else stack_.front() = zero();
    filled_ = static_cast<int>(stack_.size());
  }
}

bool ProgRpnEngine::digit_value(char d, int& out) const {
  if (d >= '0' && d <= '9') out = d - '0';
  else if (d >= 'a' && d <= 'f') out = 10 + d - 'a';
  else if (d >= 'A' && d <= 'F') out = 10 + d - 'A';
  else return false;
  return out < base_;
}

bool ProgRpnEngine::entry_fits(const std::string& text) const {
  if (text.empty() || text == "-") return true;
  std::string body = text;
  const bool neg = !body.empty() && body[0] == '-';
  if (neg) body.erase(body.begin());
  if (body.empty()) return true;
  mpz_class n;
  if (n.set_str(body, base_) != 0) return false;
  if (neg) n = -n;
  if (!signed_ || base_ != 10) {
    return n >= 0 && n <= bit_mask(bits_);
  }
  mpz_class minv;
  mpz_ui_pow_ui(minv.get_mpz_t(), 2, static_cast<unsigned long>(bits_ - 1));
  const mpz_class maxv = minv - 1;
  minv = -minv;
  return n >= minv && n <= maxv;
}

bool ProgRpnEngine::parse_entry(Value& out) const {
  std::string text = entry_;
  if (text.empty() || text == "-") {
    out = zero();
    return true;
  }
  const bool neg = text[0] == '-';
  std::string body = neg ? text.substr(1) : text;
  if (body.empty()) {
    out = zero();
    return true;
  }
  mpz_class n;
  if (n.set_str(body, base_) != 0) return false;
  if (neg) n = -n;
  out = mask_value(Value::rational(mpq_class(n)));
  return true;
}

void ProgRpnEngine::apply_parsed_entry() {
  Value parsed;
  if (parse_entry(parsed)) set_x(parsed);
}

bool ProgRpnEngine::finish_entry() {
  if (!entering_) return !error_;
  Value parsed;
  const bool ok = parse_entry(parsed);
  entering_ = false;
  entry_.clear();
  lift_ = true;
  if (!ok) {
    error_ = true;
    error_text_ = "Can't read that number";
    return false;
  }
  set_x(parsed);
  used_ = true;
  return true;
}

void ProgRpnEngine::begin_entry_if_needed() {
  if (entering_) return;
  if (lift_) lift_stack();
  entering_ = true;
  entry_.clear();
  set_x(zero());
}

void ProgRpnEngine::digit(char d) {
  int value = 0;
  if (!digit_value(d, value)) return;
  if (error_) {
    push_undo();
    clear_error();
  } else if (!entering_) {
    push_undo();
  }
  begin_entry_if_needed();
  if (entry_ == "0") entry_.clear();
  if (entry_ == "-0") entry_ = "-";
  std::string next = entry_;
  next.push_back(static_cast<char>(std::toupper(static_cast<unsigned char>(d))));
  if (!entry_fits(next)) return;
  entry_ = next;
  apply_parsed_entry();
  used_ = true;
}

void ProgRpnEngine::chs() {
  if (error_) {
    push_undo();
    clear_error();
  }
  if (entering_ && base_ == 10 && signed_) {
    std::string candidate = entry_;
    if (!candidate.empty() && candidate[0] == '-') candidate.erase(candidate.begin());
    else candidate.insert(candidate.begin(), '-');
    // Dropping the minus from INT_MIN would show a positive literal that
    // does not fit the signed word, while X stays at the wrapped minimum.
    if (!entry_fits(candidate)) return;
    entry_ = candidate;
    apply_parsed_entry();
    used_ = true;
    return;
  }
  push_undo();
  if (!finish_entry()) return;
  const mpz_class p = pattern_of(x());
  mpz_class n = from_pattern(p, bits_, true);
  n = -n;
  lastx_ = x();
  has_lastx_ = true;
  set_x(word_from_pattern(to_pattern(n, bits_)));
  lift_ = true;
  used_ = true;
}

void ProgRpnEngine::enter() {
  push_undo();
  clear_error();
  if (!finish_entry()) return;
  used_ = true;
  lift_stack();
  lift_ = false;
  entering_ = false;
  entry_.clear();
}

void ProgRpnEngine::backspace() {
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

void ProgRpnEngine::clx() {
  push_undo();
  clear_error();
  entering_ = false;
  entry_.clear();
  set_x(zero());
  lift_ = false;
}

void ProgRpnEngine::drop() {
  push_undo();
  clear_error();
  if (!finish_entry()) return;
  drop_stack();
  lift_ = true;
}

void ProgRpnEngine::clst() {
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

void ProgRpnEngine::swap_xy() {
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

void ProgRpnEngine::roll_down() {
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

void ProgRpnEngine::roll_up() {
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

void ProgRpnEngine::recall_lastx() {
  push_undo();
  clear_error();
  if (!finish_entry()) return;
  if (lift_) lift_stack();
  set_x(has_lastx_ ? lastx_ : zero());
  lift_ = true;
  used_ = true;
}

void ProgRpnEngine::store() {
  push_undo();
  clear_error();
  if (!finish_entry()) return;
  memory_ = x();
  memory_set_ = true;
}

void ProgRpnEngine::recall() {
  push_undo();
  clear_error();
  if (!finish_entry()) return;
  if (lift_) lift_stack();
  set_x(memory_set_ ? memory_ : zero());
  lift_ = true;
  used_ = true;
}

bool ProgRpnEngine::shift_count(const Value& v, mpz_class& count) const {
  if (!v.ok() || !v.is_rational() || v.q().get_den() != 1) return false;
  count = value_integer(v);
  return true;
}

void ProgRpnEngine::binary(const std::string& op) {
  push_undo();
  clear_error();
  if (!finish_entry()) return;
  const Value xv = x();
  const Value yv = y();
  const mpz_class px = pattern_of(xv);
  const mpz_class py = pattern_of(yv);
  const mpz_class sx = from_pattern(px, bits_, signed_);
  const mpz_class sy = from_pattern(py, bits_, signed_);
  mpz_class result_pat = 0;
  bool ok = true;
  std::string err;

  if (op == "+" || op == "-" || op == "*" || op == "/" || op == "mod") {
    mpz_class raw = 0;
    if (op == "+") raw = sy + sx;
    else if (op == "-") raw = sy - sx;
    else if (op == "*") raw = sy * sx;
    else {
      if (sx == 0) {
        ok = false;
        err = op == "mod" ? "Can't take MOD by zero" : "Division by zero";
      } else if (op == "/") {
        mpz_tdiv_q(raw.get_mpz_t(), sy.get_mpz_t(), sx.get_mpz_t());
      } else {
        mpz_tdiv_r(raw.get_mpz_t(), sy.get_mpz_t(), sx.get_mpz_t());
      }
    }
    if (ok) result_pat = to_pattern(raw, bits_);
  } else if (op == "and") {
    result_pat = py & px;
  } else if (op == "or") {
    result_pat = py | px;
  } else if (op == "xor") {
    result_pat = py ^ px;
  } else if (op == "shl" || op == "shr" || op == "asr" || op == "rol" || op == "ror") {
    mpz_class count = 0;
    if (!shift_count(xv, count)) {
      ok = false;
      err = "Shift by a whole number of bits";
    } else if (count < 0) {
      ok = false;
      err = "Shift by a negative count isn't supported";
    } else {
      const unsigned long mod = static_cast<unsigned long>(bits_);
      if (op == "rol" || op == "ror") {
        unsigned long rot = mpz_fdiv_ui(count.get_mpz_t(), mod);
        if (op == "ror") rot = (mod - rot) % mod;
        if (rot == 0) result_pat = py;
        else {
          mpz_class left = py;
          mpz_mul_2exp(left.get_mpz_t(), left.get_mpz_t(), static_cast<mp_bitcnt_t>(rot));
          mpz_class right = py;
          mpz_fdiv_q_2exp(right.get_mpz_t(), right.get_mpz_t(), static_cast<mp_bitcnt_t>(mod - rot));
          result_pat = to_pattern(left | right, bits_);
        }
      } else if (op == "shl") {
        if (count >= bits_) result_pat = 0;
        else {
          const unsigned long n = mpz_get_ui(count.get_mpz_t());
          mpz_class p = py;
          mpz_mul_2exp(p.get_mpz_t(), p.get_mpz_t(), static_cast<mp_bitcnt_t>(n));
          result_pat = to_pattern(p, bits_);
        }
      } else if (op == "shr") {
        const bool arith = signed_;
        if (count >= bits_) {
          const bool neg = arith && mpz_tstbit(py.get_mpz_t(), bits_ - 1) != 0;
          result_pat = neg ? bit_mask(bits_) : mpz_class(0);
        } else if (!arith) {
          const unsigned long n = mpz_get_ui(count.get_mpz_t());
          mpz_class p = py;
          mpz_fdiv_q_2exp(p.get_mpz_t(), p.get_mpz_t(), static_cast<mp_bitcnt_t>(n));
          result_pat = p;
        } else {
          const unsigned long n = mpz_get_ui(count.get_mpz_t());
          mpz_class p = py;
          mpz_fdiv_q_2exp(p.get_mpz_t(), p.get_mpz_t(), static_cast<mp_bitcnt_t>(n));
          if (n > 0 && mpz_tstbit(py.get_mpz_t(), bits_ - 1) != 0) {
            mpz_class low;
            mpz_ui_pow_ui(low.get_mpz_t(), 2, static_cast<unsigned long>(bits_) - n);
            low -= 1;
            mpz_class high = bit_mask(bits_) ^ low;
            p |= high;
          }
          result_pat = to_pattern(p, bits_);
        }
      } else {
        // ASR is always arithmetic.
        if (count >= bits_) {
          const bool neg = mpz_tstbit(py.get_mpz_t(), bits_ - 1) != 0;
          result_pat = neg ? bit_mask(bits_) : mpz_class(0);
        } else {
          const unsigned long n = mpz_get_ui(count.get_mpz_t());
          mpz_class p = py;
          mpz_fdiv_q_2exp(p.get_mpz_t(), p.get_mpz_t(), static_cast<mp_bitcnt_t>(n));
          if (n > 0 && mpz_tstbit(py.get_mpz_t(), bits_ - 1) != 0) {
            mpz_class low;
            mpz_ui_pow_ui(low.get_mpz_t(), 2, static_cast<unsigned long>(bits_) - n);
            low -= 1;
            mpz_class high = bit_mask(bits_) ^ low;
            p |= high;
          }
          result_pat = to_pattern(p, bits_);
        }
      }
    }
  } else {
    return;
  }

  if (!ok) {
    error_ = true;
    error_text_ = err;
    lift_ = true;
    return;
  }
  lastx_ = xv;
  has_lastx_ = true;
  drop_stack();
  set_x(word_from_pattern(result_pat));
  lift_ = true;
  used_ = true;
}

void ProgRpnEngine::unary(const std::string& name) {
  push_undo();
  clear_error();
  if (!finish_entry()) return;
  const Value captured = x();
  const mpz_class p = pattern_of(captured);
  mpz_class result = p;
  if (name == "not") {
    result = bit_mask(bits_) ^ p;
  } else if (name == "chs") {
    mpz_class n = from_pattern(p, bits_, true);
    n = -n;
    result = to_pattern(n, bits_);
  } else if (name == "clz") {
    int n = 0;
    for (int i = bits_ - 1; i >= 0; --i) {
      if (mpz_tstbit(p.get_mpz_t(), i)) break;
      ++n;
    }
    result = n;
  } else if (name == "pop") {
    result = mpz_popcount(p.get_mpz_t());
  } else if (name == "bswap") {
    result = 0;
    const int bytes = bits_ / 8;
    for (int i = 0; i < bytes; ++i) {
      mpz_class byte = p;
      mpz_fdiv_q_2exp(byte.get_mpz_t(), byte.get_mpz_t(), static_cast<mp_bitcnt_t>(i * 8));
      byte &= 0xff;
      mpz_mul_2exp(byte.get_mpz_t(), byte.get_mpz_t(), static_cast<mp_bitcnt_t>((bytes - 1 - i) * 8));
      result |= byte;
    }
  } else {
    return;
  }
  lastx_ = captured;
  has_lastx_ = true;
  set_x(word_from_pattern(result));
  lift_ = true;
  used_ = true;
}

void ProgRpnEngine::paste_text(const std::string& text) {
  std::string raw = fold_paste_padding(strip_utf8_bom(text));
  if (raw.empty()) {
    error_ = true;
    error_text_ = "Can't paste that";
    return;
  }
  int use_base = base_;
  std::string body = raw;
  bool prefixed = false;
  const bool neg = !body.empty() && body[0] == '-';
  const bool plus = !body.empty() && body[0] == '+';
  if (neg || plus) {
    body.erase(body.begin());
    body = trim_copy(body);
  }
  if (body.size() >= 2 && body[0] == '0' && (body[1] == 'x' || body[1] == 'X')) {
    use_base = 16;
    body = body.substr(2);
    prefixed = true;
  } else if (body.size() >= 2 && body[0] == '0' && (body[1] == 'o' || body[1] == 'O')) {
    use_base = 8;
    body = body.substr(2);
    prefixed = true;
  } else if (body.size() >= 2 && body[0] == '0' && (body[1] == 'b' || body[1] == 'B')) {
    use_base = 2;
    body = body.substr(2);
    prefixed = true;
  }
  if (body.empty()) {
    error_ = true;
    error_text_ = "Can't paste that";
    return;
  }
  for (char c : body) {
    int v = 0;
    char d = c;
    if (d >= '0' && d <= '9') v = d - '0';
    else if (d >= 'a' && d <= 'f') v = 10 + d - 'a';
    else if (d >= 'A' && d <= 'F') v = 10 + d - 'A';
    else {
      error_ = true;
      error_text_ = "Can't paste that";
      return;
    }
    if (v >= use_base) {
      error_ = true;
      error_text_ = "Can't paste that";
      return;
    }
  }
  mpz_class n;
  if (n.set_str(body, use_base) != 0) {
    error_ = true;
    error_text_ = "Can't paste that";
    return;
  }
  if (neg) n = -n;
  const bool decimal = !prefixed && use_base == 10;
  if (!paste_fits(n, bits_, signed_, decimal)) {
    error_ = true;
    error_text_ = too_big_for_word(bits_, signed_);
    return;
  }
  push_undo();
  clear_error();
  if (!finish_entry()) return;
  if (lift_) lift_stack();
  set_x(mask_value(Value::rational(mpq_class(n))));
  lift_ = true;
  used_ = true;
}

void ProgRpnEngine::set_x_bits(std::uint64_t pattern) {
  push_undo();
  // Raw bits replace X, so a pending entry is discarded rather than parsed.
  // A failed finish_entry would otherwise leave "Can't read that number".
  entering_ = false;
  entry_.clear();
  clear_error();
  mpz_class p = 0;
  for (int i = 0; i < 64; ++i) {
    if (pattern & (std::uint64_t{1} << i)) mpz_setbit(p.get_mpz_t(), i);
  }
  set_x(word_from_pattern(p));
  lift_ = true;
  used_ = true;
}

void ProgRpnEngine::toggle_bit(int bit) {
  if (bit < 0 || bit >= bits_) return;
  push_undo();
  clear_error();
  if (!finish_entry()) return;
  mpz_class p = pattern_of(x());
  if (mpz_tstbit(p.get_mpz_t(), bit)) mpz_clrbit(p.get_mpz_t(), bit);
  else mpz_setbit(p.get_mpz_t(), bit);
  set_x(word_from_pattern(p));
  lift_ = true;
  used_ = true;
}

std::string ProgRpnEngine::format_value(const Value& value) const {
  if (!value.ok()) return value.error();
  const Value shown = mask_value(value);
  Options dummy;
  dummy.programmer = true;
  dummy.word_bits = bits_;
  dummy.word_signed = signed_;
  dummy.input_base = base_;
  return format_programmer(shown, base_, bits_, signed_, false);
}

std::string ProgRpnEngine::tape_x() const { return format_value(x()); }

std::string ProgRpnEngine::width_label() const {
  return std::to_string(bits_) + (signed_ ? "S" : "U");
}

std::string ProgRpnEngine::base_label() const {
  if (base_ == 16) return "HEX";
  if (base_ == 8) return "OCT";
  if (base_ == 2) return "BIN";
  return "DEC";
}

std::vector<std::string> ProgRpnEngine::display_rows() const {
  std::vector<std::string> rows(4, "0");
  auto shown = [&](int from_x) {
    if (from_x == 0 && error_) return error_text_;
    if (from_x == 0 && entering_) return entry_.empty() ? std::string("0") : entry_;
    return format_value(get_level(from_x));
  };
  rows[0] = shown(3);
  rows[1] = shown(2);
  rows[2] = shown(1);
  rows[3] = shown(0);
  return rows;
}

}  // namespace lc

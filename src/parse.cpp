// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 LCOS <lcos@lunduke.com>

#include "parse.hpp"

#include "date.hpp"
#include "fail.hpp"
#include "phrase.hpp"
#include "text.hpp"
#include "units.hpp"

#include <cctype>

namespace lc {

namespace {

struct Token {
  enum class Kind {
    End, Num, Id, Date, Plus, Minus, Star, Slash, Caret, Percent, Bang,
    LPar, RPar, Comma, Eq, Shl, Shr, Amp, Pipe, Tilde, Sup2, Sup3, Sqrt
  } kind = Kind::End;
  std::string text;
  mpq_class number;
  int begin = 0;
  int end = 0;
  int year = 0;
  int month = 0;
  int day = 0;
};

struct LexOut {
  std::vector<Token> tokens;
  std::string error;
  bool incomplete = false;
};

bool is_ident_start(unsigned char c) {
  return std::isalpha(c) || c == '_';
}

bool is_ident_cont(unsigned char c) {
  return std::isalnum(c) || c == '_';
}

int hex_val(char c) {
  if (c >= '0' && c <= '9') return c - '0';
  if (c >= 'a' && c <= 'f') return c - 'a' + 10;
  if (c >= 'A' && c <= 'F') return c - 'A' + 10;
  return -1;
}

mpq_class q_from_mpz(const mpz_class& z) {
  mpz_class one;
  mpz_set_ui(one.get_mpz_t(), 1);
  mpq_class q(z, one);
  q.canonicalize();
  return q;
}

mpq_class parse_plain_number(const std::string& text) {
  std::string s = text;
  int exp = 0;
  const auto epos = s.find_first_of("eE");
  if (epos != std::string::npos) {
    const std::string es = s.substr(epos + 1);
    if (es.empty() || es == "+" || es == "-") {
      throw Fail("Incomplete number", true);
    }
    try {
      exp = std::stoi(es);
    } catch (...) {
      throw Fail("That exponent is too large");
    }
    s = s.substr(0, epos);
  }
  if (s.empty() || s == ".") {
    throw Fail("Incomplete number", true);
  }
  std::string digits;
  int frac = 0;
  bool saw_dot = false;
  for (char c : s) {
    if (c == '.') {
      if (saw_dot) {
        throw Fail("Too many decimal points");
      }
      saw_dot = true;
      continue;
    }
    if (c < '0' || c > '9') {
      throw Fail("Bad number");
    }
    digits.push_back(c);
    if (saw_dot) {
      ++frac;
    }
  }
  if (digits.empty()) {
    throw Fail("Incomplete number", true);
  }
  mpz_class iv;
  if (mpz_set_str(iv.get_mpz_t(), digits.c_str(), 10) != 0) {
    throw Fail("Bad number");
  }
  mpq_class q = q_from_mpz(iv);
  if (frac > 0) {
    mpz_class scale = z_pow_ui(10, static_cast<unsigned long>(frac));
    q /= q_from_mpz(scale);
    q.canonicalize();
  }
  if (exp > 0) {
    if (exp > 1000000) {
      throw Fail("That's too big to compute");
    }
    q *= q_from_mpz(z_pow_ui(10, static_cast<unsigned long>(exp)));
    q.canonicalize();
  } else if (exp < 0) {
    if (-exp > 1000000) {
      throw Fail("That's too big to compute");
    }
    q /= q_from_mpz(z_pow_ui(10, static_cast<unsigned long>(-exp)));
    q.canonicalize();
  }
  return q;
}

mpq_class parse_prefixed(const std::string& digits, int base) {
  if (digits.empty()) {
    throw Fail("Incomplete number", true);
  }
  mpz_class z;
  if (mpz_set_str(z.get_mpz_t(), digits.c_str(), base) != 0) {
    throw Fail("Bad number");
  }
  return q_from_mpz(z);
}

LexOut lex(const std::string& in, int input_base = 10) {
  LexOut out;
  const int n = static_cast<int>(in.size());
  int i = 0;
  auto push = [&](Token t) { out.tokens.push_back(std::move(t)); };
  try {
    while (i < n) {
      unsigned char c = static_cast<unsigned char>(in[static_cast<std::size_t>(i)]);
      if (std::isspace(c)) {
        ++i;
        continue;
      }
      const int begin = i;
      // UTF-8 operators and degree sign.
      if (c == 0xC2 && i + 1 < n) {
        const unsigned char c2 = static_cast<unsigned char>(in[static_cast<std::size_t>(i + 1)]);
        if (c2 == 0xB0) {  // °
          int j = i + 2;
          if (j < n) {
            char u = in[static_cast<std::size_t>(j)];
            if (u == 'C' || u == 'c' || u == 'F' || u == 'f') {
              Token t;
              t.kind = Token::Kind::Id;
              t.text = std::string("°") + static_cast<char>(std::tolower(static_cast<unsigned char>(u)));
              t.begin = begin;
              t.end = j + 1;
              push(std::move(t));
              i = j + 1;
              continue;
            }
          }
          throw Fail("Write °C or °F");
        }
        if (c2 == 0xB2) {  // ²
          Token t;
          t.kind = Token::Kind::Sup2;
          t.text = "^2";
          t.begin = begin;
          t.end = i + 2;
          push(std::move(t));
          i += 2;
          continue;
        }
        if (c2 == 0xB3) {  // ³
          Token t;
          t.kind = Token::Kind::Sup3;
          t.text = "^3";
          t.begin = begin;
          t.end = i + 2;
          push(std::move(t));
          i += 2;
          continue;
        }
        if (c2 == 0xB7) {  // ·
          Token t;
          t.kind = Token::Kind::Star;
          t.text = "*";
          t.begin = begin;
          t.end = i + 2;
          push(std::move(t));
          i += 2;
          continue;
        }
      }
      // × is U+00D7 (UTF-8 C3 97) and ÷ is U+00F7 (UTF-8 C3 B7).
      if (c == 0xC3 && i + 1 < n) {
        const unsigned char c2 = static_cast<unsigned char>(in[static_cast<std::size_t>(i + 1)]);
        if (c2 == 0x97) {
          Token t;
          t.kind = Token::Kind::Star;
          t.text = "*";
          t.begin = begin;
          t.end = i + 2;
          push(std::move(t));
          i += 2;
          continue;
        }
        if (c2 == 0xB7) {
          Token t;
          t.kind = Token::Kind::Slash;
          t.text = "/";
          t.begin = begin;
          t.end = i + 2;
          push(std::move(t));
          i += 2;
          continue;
        }
      }
      if (c == 0xE2 && i + 2 < n &&
          static_cast<unsigned char>(in[static_cast<std::size_t>(i + 1)]) == 0x88 &&
          static_cast<unsigned char>(in[static_cast<std::size_t>(i + 2)]) == 0x92) {
        Token t;
        t.kind = Token::Kind::Minus;
        t.text = "-";
        t.begin = begin;
        t.end = i + 3;
        push(std::move(t));
        i += 3;
        continue;
      }
      if (c == 0xE2 && i + 2 < n &&
          static_cast<unsigned char>(in[static_cast<std::size_t>(i + 1)]) == 0x88 &&
          static_cast<unsigned char>(in[static_cast<std::size_t>(i + 2)]) == 0x9A) {
        Token t;
        t.kind = Token::Kind::Sqrt;
        t.text = "sqrt";
        t.begin = begin;
        t.end = i + 3;
        push(std::move(t));
        i += 3;
        continue;
      }
      if (c == 0xCF && i + 1 < n &&
          static_cast<unsigned char>(in[static_cast<std::size_t>(i + 1)]) == 0x80) {
        Token t;
        t.kind = Token::Kind::Id;
        t.text = "pi";
        t.begin = begin;
        t.end = i + 2;
        push(std::move(t));
        i += 2;
        continue;
      }

      if (c == '0' && i + 1 < n && (in[static_cast<std::size_t>(i + 1)] == 'x' ||
                                   in[static_cast<std::size_t>(i + 1)] == 'X' ||
                                   in[static_cast<std::size_t>(i + 1)] == 'b' ||
                                   in[static_cast<std::size_t>(i + 1)] == 'B' ||
                                   in[static_cast<std::size_t>(i + 1)] == 'o' ||
                                   in[static_cast<std::size_t>(i + 1)] == 'O')) {
        const char sig = in[static_cast<std::size_t>(i + 1)];
        int base = 16;
        if (sig == 'b' || sig == 'B') base = 2;
        if (sig == 'o' || sig == 'O') base = 8;
        int j = i + 2;
        const int ds = j;
        while (j < n && hex_val(in[static_cast<std::size_t>(j)]) >= 0 &&
               hex_val(in[static_cast<std::size_t>(j)]) < base) {
          ++j;
        }
        if (j == ds) {
          throw Fail("Incomplete number", true);
        }
        Token t;
        t.kind = Token::Kind::Num;
        t.text = in.substr(static_cast<std::size_t>(begin), static_cast<std::size_t>(j - begin));
        t.number = parse_prefixed(in.substr(static_cast<std::size_t>(ds), static_cast<std::size_t>(j - ds)), base);
        t.begin = begin;
        t.end = j;
        push(std::move(t));
        i = j;
        continue;
      }

      // ISO date YYYY-MM-DD jammed together, so it is not subtraction.
      if (std::isdigit(c)) {
        int j = i;
        while (j < n && std::isdigit(static_cast<unsigned char>(in[static_cast<std::size_t>(j)]))) {
          ++j;
        }
        if (j - i == 4 && j < n && in[static_cast<std::size_t>(j)] == '-' &&
            j + 1 < n && std::isdigit(static_cast<unsigned char>(in[static_cast<std::size_t>(j + 1)]))) {
          int k = j + 1;
          while (k < n && std::isdigit(static_cast<unsigned char>(in[static_cast<std::size_t>(k)]))) {
            ++k;
          }
          if (k > j + 1 && k < n && in[static_cast<std::size_t>(k)] == '-' &&
              k + 1 < n && std::isdigit(static_cast<unsigned char>(in[static_cast<std::size_t>(k + 1)]))) {
            int m1 = j + 1;
            int m2 = k;
            int d1 = k + 1;
            int d2 = d1;
            while (d2 < n && std::isdigit(static_cast<unsigned char>(in[static_cast<std::size_t>(d2)]))) {
              ++d2;
            }
            if (m2 - m1 >= 1 && m2 - m1 <= 2 && d2 - d1 >= 1 && d2 - d1 <= 2) {
              Token t;
              t.kind = Token::Kind::Date;
              t.year = std::stoi(in.substr(static_cast<std::size_t>(i), 4));
              t.month = std::stoi(in.substr(static_cast<std::size_t>(m1), static_cast<std::size_t>(m2 - m1)));
              t.day = std::stoi(in.substr(static_cast<std::size_t>(d1), static_cast<std::size_t>(d2 - d1)));
              t.text = in.substr(static_cast<std::size_t>(begin), static_cast<std::size_t>(d2 - begin));
              t.begin = begin;
              t.end = d2;
              push(std::move(t));
              i = d2;
              continue;
            }
          }
        }
      }

      if ((input_base == 2 || input_base == 8 || input_base == 16) && std::isdigit(c)) {
        if (hex_val(static_cast<char>(c)) >= input_base) {
          throw Fail("That digit doesn't fit this base");
        }
        int j = i;
        while (j < n) {
          const int hv = hex_val(in[static_cast<std::size_t>(j)]);
          if (hv < 0 || hv >= input_base) break;
          ++j;
        }
        if (j < n && in[static_cast<std::size_t>(j)] == '.') {
          const char* kind = input_base == 16 ? "Hexadecimal" : input_base == 8 ? "Octal" : "Binary";
          throw Fail(std::string(kind) + " numbers are whole numbers");
        }
        if (j < n && std::isdigit(static_cast<unsigned char>(in[static_cast<std::size_t>(j)]))) {
          throw Fail("That digit doesn't fit this base");
        }
        Token t;
        t.kind = Token::Kind::Num;
        t.text = in.substr(static_cast<std::size_t>(begin), static_cast<std::size_t>(j - begin));
        t.number = parse_prefixed(t.text, input_base);
        t.begin = begin;
        t.end = j;
        push(std::move(t));
        i = j;
        continue;
      }

      if (std::isdigit(c) || (c == '.' && i + 1 < n &&
                              std::isdigit(static_cast<unsigned char>(in[static_cast<std::size_t>(i + 1)])))) {
        int j = i;
        if (in[static_cast<std::size_t>(j)] == '.') {
          ++j;
        }
        while (j < n && std::isdigit(static_cast<unsigned char>(in[static_cast<std::size_t>(j)]))) {
          ++j;
        }
        if (j < n && in[static_cast<std::size_t>(j)] == '.' &&
            (i == begin ? in[static_cast<std::size_t>(begin)] != '.' : true)) {
          // A second dot only if we have not consumed one yet.
        }
        if (in[static_cast<std::size_t>(begin)] != '.' && j < n && in[static_cast<std::size_t>(j)] == '.') {
          ++j;
          while (j < n && std::isdigit(static_cast<unsigned char>(in[static_cast<std::size_t>(j)]))) {
            ++j;
          }
        }
        if (j < n && (in[static_cast<std::size_t>(j)] == 'e' || in[static_cast<std::size_t>(j)] == 'E')) {
          // 2e is 2*e. An exponent needs digits, or a sign and digits.
          int k = j + 1;
          if (k < n && (in[static_cast<std::size_t>(k)] == '+' || in[static_cast<std::size_t>(k)] == '-')) {
            const int sign_at = k;
            ++k;
            if (k < n && std::isdigit(static_cast<unsigned char>(in[static_cast<std::size_t>(k)]))) {
              while (k < n && std::isdigit(static_cast<unsigned char>(in[static_cast<std::size_t>(k)]))) {
                ++k;
              }
              j = k;
            }
            (void)sign_at;
          } else {
            const int ds = k;
            while (k < n && std::isdigit(static_cast<unsigned char>(in[static_cast<std::size_t>(k)]))) {
              ++k;
            }
            if (k != ds) j = k;
          }
        }
        Token t;
        t.kind = Token::Kind::Num;
        t.text = in.substr(static_cast<std::size_t>(begin), static_cast<std::size_t>(j - begin));
        t.number = parse_plain_number(t.text);
        t.begin = begin;
        t.end = j;
        push(std::move(t));
        i = j;
        continue;
      }

      if (is_ident_start(c)) {
        int j = i + 1;
        while (j < n && is_ident_cont(static_cast<unsigned char>(in[static_cast<std::size_t>(j)]))) {
          ++j;
        }
        const std::string word = in.substr(static_cast<std::size_t>(begin), static_cast<std::size_t>(j - begin));
        if (input_base == 16) {
          bool hex = !word.empty();
          for (char ch : word) {
            if (hex_val(ch) < 0) hex = false;
          }
          if (hex) {
            Token t;
            t.kind = Token::Kind::Num;
            t.text = word;
            t.number = parse_prefixed(word, 16);
            t.begin = begin;
            t.end = j;
            push(std::move(t));
            i = j;
            continue;
          }
        }
        int split = 0;
        if (!known_unit(word)) {
          for (int len = static_cast<int>(word.size()) - 1; len >= 1; --len) {
            if (!std::isdigit(static_cast<unsigned char>(word[static_cast<std::size_t>(len)]))) continue;
            if (known_unit(word.substr(0, static_cast<std::size_t>(len)))) {
              split = len;
              break;
            }
          }
        }
        if (split > 0) {
          Token t;
          t.kind = Token::Kind::Id;
          t.text = word.substr(0, static_cast<std::size_t>(split));
          t.begin = begin;
          t.end = begin + split;
          push(std::move(t));
          i = begin + split;
          continue;
        }
        Token t;
        t.kind = Token::Kind::Id;
        t.text = word;
        t.begin = begin;
        t.end = j;
        push(std::move(t));
        i = j;
        continue;
      }

      Token t;
      t.begin = begin;
      t.text = in.substr(static_cast<std::size_t>(begin), 1);
      if (c == '+') t.kind = Token::Kind::Plus;
      else if (c == '-') t.kind = Token::Kind::Minus;
      else if (c == '*') {
        if (i + 1 < n && in[static_cast<std::size_t>(i + 1)] == '*') {
          t.kind = Token::Kind::Caret;
          t.text = "**";
          t.end = i + 2;
          push(std::move(t));
          i += 2;
          continue;
        }
        t.kind = Token::Kind::Star;
      } else if (c == '/') t.kind = Token::Kind::Slash;
      else if (c == '^') t.kind = Token::Kind::Caret;
      else if (c == '%') t.kind = Token::Kind::Percent;
      else if (c == '!') t.kind = Token::Kind::Bang;
      else if (c == '(') t.kind = Token::Kind::LPar;
      else if (c == ')') t.kind = Token::Kind::RPar;
      else if (c == ',') t.kind = Token::Kind::Comma;
      else if (c == '=') t.kind = Token::Kind::Eq;
      else if (c == '&') t.kind = Token::Kind::Amp;
      else if (c == '|') t.kind = Token::Kind::Pipe;
      else if (c == '~') t.kind = Token::Kind::Tilde;
      else if (c == '<') {
        if (i + 1 < n && in[static_cast<std::size_t>(i + 1)] == '<') {
          t.kind = Token::Kind::Shl;
          t.text = "<<";
          t.end = i + 2;
          push(std::move(t));
          i += 2;
          continue;
        }
        throw Fail("Unknown character '<'");
      } else if (c == '>') {
        if (i + 1 < n && in[static_cast<std::size_t>(i + 1)] == '>') {
          t.kind = Token::Kind::Shr;
          t.text = ">>";
          t.end = i + 2;
          push(std::move(t));
          i += 2;
          continue;
        }
        throw Fail("Unknown character '>'");
      } else {
        throw Fail(std::string("Unknown character '") + static_cast<char>(c) + "'");
      }
      t.end = i + 1;
      push(std::move(t));
      ++i;
    }
    Token end;
    end.kind = Token::Kind::End;
    end.begin = n;
    end.end = n;
    push(std::move(end));
  } catch (const Fail& e) {
    out.error = e.what();
    out.incomplete = e.incomplete;
  }
  return out;
}

bool is_hex_word(const std::string& s) {
  if (s.empty()) return false;
  bool letter = false;
  for (char c : s) {
    if (hex_val(c) < 0) return false;
    if ((c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F')) letter = true;
  }
  return letter;
}

bool reserved_word(const std::string& name) {
  const std::string s = lower_ascii(name);
  static const char* kWords[] = {
      "and", "or", "xor", "not", "of", "in", "to", "mod", "today", "tomorrow",
      "yesterday", "ans", "pi", "e", "phi", "sin", "cos", "tan", "asin", "acos",
      "atan", "atan2", "sinh", "cosh", "tanh", "ln", "log", "log10", "log2",
      "exp", "sqrt", "cbrt", "abs", "floor", "ceil", "round", "fact", "factorial",
      "gcd", "lcm", "min", "max", "pow", "shl", "shr", nullptr};
  if (month_from_name(s) != 0) return true;
  if (known_unit(s)) return true;
  for (int i = 0; kWords[i]; ++i) {
    if (s == kWords[i]) return true;
  }
  return false;
}

struct Parser {
  std::vector<Token> tokens;
  int pos = 0;
  int depth = 0;

  const Token& cur() const { return tokens[static_cast<std::size_t>(pos)]; }
  bool at(Token::Kind k) const { return cur().kind == k; }
  bool id_is(const char* s) const {
    return cur().kind == Token::Kind::Id && ieq(cur().text, s);
  }

  bool id_at(int index, const char* s) const {
    if (index < 0 || index >= static_cast<int>(tokens.size())) return false;
    const Token& t = tokens[static_cast<std::size_t>(index)];
    return t.kind == Token::Kind::Id && ieq(t.text, s);
  }

  const Token& advance() {
    const Token& t = cur();
    if (t.kind != Token::Kind::End) ++pos;
    return t;
  }

  [[noreturn]] void fail(const std::string& m, bool inc = false) const {
    throw Fail(m, inc, cur().begin, cur().end);
  }

  struct DepthGuard {
    Parser* p;
    explicit DepthGuard(Parser* p) : p(p) {
      if (++p->depth > 256) {
        throw Fail("That expression is nested too deeply");
      }
    }
    ~DepthGuard() { --p->depth; }
  };

  bool is_fl_oz_at(int index) const {
    if (index < 0 || index + 1 >= static_cast<int>(tokens.size())) return false;
    const Token& a = tokens[static_cast<std::size_t>(index)];
    const Token& b = tokens[static_cast<std::size_t>(index + 1)];
    return a.kind == Token::Kind::Id && b.kind == Token::Kind::Id && ieq(a.text, "fl") && ieq(b.text, "oz");
  }

  bool is_unit_token(int index) const {
    if (index < 0 || index >= static_cast<int>(tokens.size())) return false;
    if (is_fl_oz_at(index)) return true;
    const Token& t = tokens[static_cast<std::size_t>(index)];
    return t.kind == Token::Kind::Id && known_unit(t.text);
  }

  bool is_volume_name(const std::string& name) const {
    const UnitInfo* info = lookup_unit(name);
    return info && info->dim.L == 3 && info->dim.M == 0 && info->dim.T == 0 && info->dim.B == 0 &&
           info->dim.K == 0 && !info->inverse;
  }

  bool keyword_id() const {
    if (!at(Token::Kind::Id)) return false;
    const std::string s = lower_ascii(cur().text);
    return s == "of" || s == "mod" || s == "and" || s == "or" || s == "xor" ||
           s == "not" || s == "in" || s == "to" || s == "shl" || s == "shr";
  }

  std::unique_ptr<Node> node_from(const Token& t, Node::Kind kind) {
    auto n = std::make_unique<Node>();
    n->kind = kind;
    n->text = t.text;
    n->begin = t.begin;
    n->end = t.end;
    n->number = t.number;
    return n;
  }

  std::unique_ptr<Node> make_bin(const std::string& op, std::unique_ptr<Node> a,
                                std::unique_ptr<Node> b, bool implicit = false) {
    auto n = std::make_unique<Node>();
    n->kind = Node::Kind::Binary;
    n->text = op;
    n->implicit = implicit;
    n->begin = a->begin;
    n->end = b->end;
    n->kids.push_back(std::move(a));
    n->kids.push_back(std::move(b));
    return n;
  }

  std::unique_ptr<Node> make_unary(const std::string& op, std::unique_ptr<Node> a) {
    auto n = std::make_unique<Node>();
    n->kind = Node::Kind::Unary;
    n->text = op;
    n->begin = a->begin;
    n->end = a->end;
    n->kids.push_back(std::move(a));
    return n;
  }

  std::unique_ptr<Node> make_num(long v) {
    Token t;
    t.kind = Token::Kind::Num;
    t.text = std::to_string(v);
    t.number = q_make(v, 1);
    return node_from(t, Node::Kind::Number);
  }

  UNode parse_unit_atom() {
    if (!is_unit_token(pos)) {
      fail("Expected a unit");
    }
    if (is_fl_oz_at(pos)) {
      const Token fl = advance();
      const Token oz = advance();
      const UnitInfo* info = lookup_unit("floz");
      UNode u;
      u.type = UNode::Type::Atom;
      u.name = "floz";
      u.exp = 1;
      u.symbol = info ? info->symbol : "fl oz";
      u.begin = fl.begin;
      u.end = oz.end;
      return u;
    }
    const Token name = advance();
    if ((ieq(name.text, "l") || ieq(name.text, "liter") || ieq(name.text, "litre")) &&
        at(Token::Kind::Slash) && pos + 2 < static_cast<int>(tokens.size()) &&
        tokens[static_cast<std::size_t>(pos + 1)].kind == Token::Kind::Num &&
        tokens[static_cast<std::size_t>(pos + 1)].number == 100 &&
        tokens[static_cast<std::size_t>(pos + 2)].kind == Token::Kind::Id &&
        ieq(tokens[static_cast<std::size_t>(pos + 2)].text, "km")) {
      advance();
      advance();
      const Token km = advance();
      const UnitInfo* info = lookup_unit("l/100km");
      UNode u;
      u.type = UNode::Type::Atom;
      u.name = "L/100km";
      u.exp = 1;
      u.symbol = info ? info->symbol : "L/100km";
      u.begin = name.begin;
      u.end = km.end;
      return u;
    }
    int exp = 1;
    // 5km2 is 5 km^2 when the digit is jammed against the unit name.
    // "km 2" keeps the space and is not an exponent.
    if (at(Token::Kind::Num) && cur().begin == name.end &&
        mpz_cmp_ui(cur().number.get_den_mpz_t(), 1) == 0 &&
        mpz_fits_slong_p(cur().number.get_num_mpz_t())) {
      const long ev = mpz_get_si(cur().number.get_num_mpz_t());
      const bool mixed = pos + 1 < static_cast<int>(tokens.size()) && is_unit_token(pos + 1) &&
                         tokens[static_cast<std::size_t>(pos + 1)].begin == cur().end;
      // 5km2 is km^2. 5ft11in stays feet and inches, so a unit jammed
      // onto the digits is not an exponent.
      if (!mixed && ev >= 1 && ev <= 12) {
        exp = static_cast<int>(ev);
        advance();
      }
    }
    if (exp == 1 && at(Token::Kind::Caret)) {
      advance();
      const bool paren = at(Token::Kind::LPar);
      if (paren) advance();
      bool neg = false;
      if (at(Token::Kind::Minus)) {
        neg = true;
        advance();
      }
      if (!at(Token::Kind::Num)) {
        fail("Expected a unit exponent", true);
      }
      const Token e = advance();
      if (paren) {
        if (!at(Token::Kind::RPar)) {
          fail("Missing ')'", true);
        }
        advance();
      }
      if (mpz_cmp_ui(e.number.get_den_mpz_t(), 1) != 0) {
        fail("Unit exponents need to be small whole numbers");
      }
      // Compare the full integer before any cast. A value that fits in a
      // long but not in int (2^32+2) used to become 2.
      mpz_class expz;
      mpz_set(expz.get_mpz_t(), e.number.get_num_mpz_t());
      if (neg) expz = -expz;
      if (expz == 0 || expz > 12 || expz < -12) {
        fail("That unit exponent is out of range");
      }
      exp = static_cast<int>(mpz_get_si(expz.get_mpz_t()));
    } else if (at(Token::Kind::Sup2)) {
      advance();
      exp = 2;
    } else if (at(Token::Kind::Sup3)) {
      advance();
      exp = 3;
    }
    const UnitInfo* info = lookup_unit(name.text);
    UNode u;
    u.type = UNode::Type::Atom;
    u.name = name.text;
    u.exp = exp;
    u.begin = name.begin;
    u.end = name.end;
    u.symbol = info ? info->symbol : name.text;
    if (exp != 1) {
      u.symbol += "^" + std::to_string(exp);
    }
    return u;
  }

  UNode parse_unit_expr() {
    UNode left = parse_unit_atom();
    while ((at(Token::Kind::Slash) || at(Token::Kind::Star)) && is_unit_token(pos + 1)) {
      const bool div = at(Token::Kind::Slash);
      advance();
      UNode right = parse_unit_atom();
      UNode combo;
      combo.type = div ? UNode::Type::Div : UNode::Type::Mul;
      combo.symbol = div ? left.symbol + "/" + right.symbol : left.symbol + "*" + right.symbol;
      combo.kids.push_back(std::move(left));
      combo.kids.push_back(std::move(right));
      left = std::move(combo);
    }
    return left;
  }

  std::unique_ptr<Node> wrap_unit(std::unique_ptr<Node> coef, UNode unit) {
    auto n = std::make_unique<Node>();
    n->kind = Node::Kind::Unit;
    n->begin = coef->begin;
    n->end = coef->end;
    n->unit = std::move(unit);
    n->kids.push_back(std::move(coef));
    return n;
  }

  std::unique_ptr<Node> parse_number_with_unit() {
    if (!at(Token::Kind::Num)) {
      fail("Expected a number");
    }
    auto n = node_from(advance(), Node::Kind::Number);
    if (!is_unit_token(pos)) {
      fail("Expected a unit after " + n->text);
    }
    return wrap_unit(std::move(n), parse_unit_expr());
  }

  std::unique_ptr<Node> parse_call(const Token& name) {
    advance();  // (
    auto n = std::make_unique<Node>();
    n->kind = Node::Kind::Call;
    n->text = lower_ascii(name.text);
    n->begin = name.begin;
    if (!at(Token::Kind::RPar)) {
      while (true) {
        n->kids.push_back(parse_expr());
        if (at(Token::Kind::Comma)) {
          advance();
          if (at(Token::Kind::RPar) || at(Token::Kind::End)) {
            fail("Expected another argument", true);
          }
          continue;
        }
        break;
      }
    }
    if (!at(Token::Kind::RPar)) {
      fail("Missing ')'", true);
    }
    const Token rp = advance();
    n->end = rp.end;
    return n;
  }

  std::unique_ptr<Node> parse_date_after_month(const Token& month) {
    const int m = month_from_name(month.text);
    if (!at(Token::Kind::Num)) {
      fail(std::string(month_name(m)) + " needs a day, for example Dec 25", true);
    }
    const Token day = advance();
    if (mpz_cmp_ui(day.number.get_den_mpz_t(), 1) != 0 || day.number < 1 || day.number > 31) {
      fail("That day doesn't look right");
    }
    if (at(Token::Kind::Comma)) {
      advance();
    }
    int year = 0;
    int end = day.end;
    if (at(Token::Kind::Num)) {
      const Token y = cur();
      if (mpz_cmp_ui(y.number.get_den_mpz_t(), 1) == 0 && y.number >= 1 && y.number <= 9999) {
        year = static_cast<int>(mpz_get_si(y.number.get_num_mpz_t()));
        end = y.end;
        advance();
      }
    }
    auto n = std::make_unique<Node>();
    n->kind = Node::Kind::Date;
    n->month = m;
    n->day = static_cast<int>(mpz_get_si(day.number.get_num_mpz_t()));
    n->year = year;
    n->begin = month.begin;
    n->end = end;
    n->text = month.text;
    return n;
  }

  std::unique_ptr<Node> parse_primary() {
    DepthGuard guard(this);
    if (at(Token::Kind::Num)) {
      return node_from(advance(), Node::Kind::Number);
    }
    if (at(Token::Kind::Date)) {
      const Token t = advance();
      auto n = std::make_unique<Node>();
      n->kind = Node::Kind::Date;
      n->year = t.year;
      n->month = t.month;
      n->day = t.day;
      n->begin = t.begin;
      n->end = t.end;
      n->text = t.text;
      return n;
    }
    if (at(Token::Kind::Id)) {
      const Token name = cur();
      if ((id_is("sum") || id_is("average")) && pos + 1 < static_cast<int>(tokens.size()) &&
          tokens[static_cast<std::size_t>(pos + 1)].kind == Token::Kind::Id &&
          ieq(tokens[static_cast<std::size_t>(pos + 1)].text, "above")) {
        const Token first = advance();
        const Token second = advance();
        auto n = std::make_unique<Node>();
        n->kind = Node::Kind::Aggregate;
        n->text = ieq(first.text, "average") ? "average" : "sum";
        n->begin = first.begin;
        n->end = second.end;
        return n;
      }
      if (id_is("total")) {
        const Token first = advance();
        auto n = std::make_unique<Node>();
        n->kind = Node::Kind::Aggregate;
        n->text = "sum";
        n->begin = first.begin;
        n->end = first.end;
        return n;
      }
      if (is_volume_name(name.text) && pos + 1 < static_cast<int>(tokens.size()) &&
          tokens[static_cast<std::size_t>(pos + 1)].kind == Token::Kind::Id &&
          known_ingredient(tokens[static_cast<std::size_t>(pos + 1)].text)) {
        auto one = make_num(1);
        one->begin = name.begin;
        one->end = name.begin;
        UNode unit = parse_unit_atom();
        auto wrapped = wrap_unit(std::move(one), std::move(unit));
        wrapped->end = tokens[static_cast<std::size_t>(pos - 1)].end;
        const Token ing = advance();
        auto n = std::make_unique<Node>();
        n->kind = Node::Kind::Density;
        n->text = canonical_ingredient(ing.text);
        n->begin = name.begin;
        n->end = ing.end;
        n->kids.push_back(std::move(wrapped));
        return n;
      }
      if (month_from_name(name.text) && pos + 1 < static_cast<int>(tokens.size()) &&
          tokens[static_cast<std::size_t>(pos + 1)].kind == Token::Kind::Num) {
        advance();
        return parse_date_after_month(name);
      }
      if (ieq(name.text, "today") || ieq(name.text, "tomorrow") || ieq(name.text, "yesterday")) {
        advance();
        auto n = std::make_unique<Node>();
        n->kind = Node::Kind::Date;
        n->today = ieq(name.text, "today");
        n->tomorrow = ieq(name.text, "tomorrow");
        n->yesterday = ieq(name.text, "yesterday");
        n->text = lower_ascii(name.text);
        n->begin = name.begin;
        n->end = name.end;
        return n;
      }
      if (pos + 1 < static_cast<int>(tokens.size()) &&
          tokens[static_cast<std::size_t>(pos + 1)].kind == Token::Kind::LPar) {
        advance();
        return parse_call(name);
      }
      advance();
      return node_from(name, Node::Kind::Ident);
    }
    if (at(Token::Kind::LPar)) {
      advance();
      if (at(Token::Kind::RPar) || at(Token::Kind::End)) {
        fail("Empty parentheses", true);
      }
      auto e = parse_expr();
      if (!at(Token::Kind::RPar)) {
        fail("Missing ')'", true);
      }
      const Token rp = advance();
      e->end = rp.end;
      return e;
    }
    if (at(Token::Kind::End)) {
      fail("Expression is incomplete", true);
    }
    fail("Unexpected '" + cur().text + "'");
  }

  std::unique_ptr<Node> parse_postfix() {
    auto e = parse_primary();
    while (true) {
      if (at(Token::Kind::Percent)) {
        const Token t = advance();
        e = make_unary("%", std::move(e));
        e->end = t.end;
        continue;
      }
      if (at(Token::Kind::Bang)) {
        const Token t = advance();
        e = make_unary("!", std::move(e));
        e->end = t.end;
        continue;
      }
      if (at(Token::Kind::Sup2)) {
        const Token t = advance();
        e = make_bin("^", std::move(e), make_num(2));
        e->end = t.end;
        continue;
      }
      if (at(Token::Kind::Sup3)) {
        const Token t = advance();
        e = make_bin("^", std::move(e), make_num(3));
        e->end = t.end;
        continue;
      }
      if (is_unit_token(pos)) {
        // One unit expression, then a chain like "5 ft 11 in". A following
        // "in" is the conversion keyword and belongs to parse_expr.
        // "cup flour in g" already carries a unit, so that "in" is not inches.
        // "(20 C - 10 C) in F" is the same conversion after a parenthesized value.
        const bool next_unit = pos + 1 < static_cast<int>(tokens.size()) && is_unit_token(pos + 1);
        // A bare number still takes "in" as inches: "1 in in px". A finished
        // quantity, including "(20 C - 10 C)", treats the next "in" as conversion.
        const bool conversion = (id_is("in") || id_is("to")) && next_unit && !plain_numeric(e.get());
        if (conversion) break;
        UNode unit = parse_unit_expr();
        e = wrap_unit(std::move(e), std::move(unit));
        if (pos > 0) e->end = tokens[static_cast<std::size_t>(pos - 1)].end;
        while (at(Token::Kind::Num) && is_unit_token(pos + 1)) {
          auto rhs = parse_number_with_unit();
          e = make_bin("+", std::move(e), std::move(rhs), true);
        }
        if (at(Token::Kind::Id) && known_ingredient(cur().text)) {
          const Token ing = advance();
          auto n = std::make_unique<Node>();
          n->kind = Node::Kind::Density;
          n->text = canonical_ingredient(ing.text);
          n->begin = e->begin;
          n->end = ing.end;
          n->kids.push_back(std::move(e));
          e = std::move(n);
        }
        break;
      }
      break;
    }
    return e;
  }

  std::unique_ptr<Node> parse_unary() {
    DepthGuard guard(this);
    if (at(Token::Kind::Plus)) {
      advance();
      return parse_unary();
    }
    if (at(Token::Kind::Minus)) {
      const Token t = advance();
      auto e = make_unary("-", parse_unary());
      e->begin = t.begin;
      return e;
    }
    if (at(Token::Kind::Tilde) || id_is("not")) {
      const Token t = advance();
      auto e = make_unary("not", parse_unary());
      e->begin = t.begin;
      return e;
    }
    if (at(Token::Kind::Sqrt)) {
      const Token t = advance();
      auto n = std::make_unique<Node>();
      n->kind = Node::Kind::Call;
      n->text = "sqrt";
      n->begin = t.begin;
      n->kids.push_back(parse_unary());
      n->end = n->kids[0]->end;
      return n;
    }
    return parse_power();
  }

  std::unique_ptr<Node> parse_power() {
    auto e = parse_postfix();
    if (at(Token::Kind::Caret)) {
      advance();
      auto rhs = parse_unary();
      e = make_bin("^", std::move(e), std::move(rhs));
    }
    return e;
  }

  bool implicit_term() const {
    if (at(Token::Kind::LPar)) return true;
    return at(Token::Kind::Id) && !keyword_id() && !is_unit_token(pos);
  }

  static bool plain_numeric(const Node* n) {
    if (!n) return false;
    if (n->kind == Node::Kind::Number) return true;
    if (n->kind == Node::Kind::Unary && n->text == "-" && !n->kids.empty()) {
      return plain_numeric(n->kids[0].get());
    }
    if (n->kind == Node::Kind::Binary && n->text == "/" && !n->implicit && n->kids.size() == 2) {
      return plain_numeric(n->kids[0].get()) && plain_numeric(n->kids[1].get());
    }
    return false;
  }

  std::unique_ptr<Node> parse_product() {
    auto e = parse_unary();
    while (true) {
      std::string op;
      bool implicit = false;
      if (at(Token::Kind::Star)) op = "*";
      else if (at(Token::Kind::Slash)) op = "/";
      else if (id_is("of")) op = "of";
      else if (id_is("mod")) op = "mod";
      else if (implicit_term()) {
        op = "*";
        implicit = true;
      } else {
        break;
      }
      if (!implicit) {
        advance();
        if (at(Token::Kind::End)) {
          fail("Expression is incomplete", true);
        }
      }
      // 1/2 s is half a second. 1/(2 s) and (1/2) s stay explicit, and
      // 4 m / 2 s still divides two lengths because the left side is not a
      // bare numeric fraction.
      // A finished quantity divided by a bare number leaves "in"/"to" for
      // conversion: "5 m / 2 in cm" and "100 C / 2 in F". "2 in" stays inches,
      // and "1 in in cm" still reads the first "in" as inches.
      if (op == "/" && !plain_numeric(e.get()) && at(Token::Kind::Num) &&
          (id_at(pos + 1, "in") || id_at(pos + 1, "to")) && is_unit_token(pos + 2)) {
        auto rhs = node_from(advance(), Node::Kind::Number);
        e = make_bin("/", std::move(e), std::move(rhs));
        break;
      }
      if (op == "/" && at(Token::Kind::Num) && is_unit_token(pos + 1) && plain_numeric(e.get())) {
        auto rhs = node_from(advance(), Node::Kind::Number);
        e = make_bin("/", std::move(e), std::move(rhs));
        UNode unit = parse_unit_expr();
        e = wrap_unit(std::move(e), std::move(unit));
        while (at(Token::Kind::Num) && is_unit_token(pos + 1)) {
          auto more = parse_number_with_unit();
          e = make_bin("+", std::move(e), std::move(more), true);
        }
        continue;
      }
      auto rhs = parse_unary();
      e = make_bin(op, std::move(e), std::move(rhs), implicit);
    }
    return e;
  }

  std::unique_ptr<Node> parse_sum() {
    auto e = parse_product();
    while (at(Token::Kind::Plus) || at(Token::Kind::Minus)) {
      const std::string op = at(Token::Kind::Plus) ? "+" : "-";
      advance();
      if (at(Token::Kind::End)) {
        fail("Expression is incomplete", true);
      }
      auto rhs = parse_product();
      e = make_bin(op, std::move(e), std::move(rhs));
    }
    return e;
  }

  std::unique_ptr<Node> parse_shift() {
    auto e = parse_sum();
    while (at(Token::Kind::Shl) || at(Token::Kind::Shr) || id_is("shl") || id_is("shr")) {
      std::string op = "shl";
      if (at(Token::Kind::Shr) || id_is("shr")) op = "shr";
      advance();
      if (at(Token::Kind::End)) fail("Expression is incomplete", true);
      auto rhs = parse_sum();
      e = make_bin(op, std::move(e), std::move(rhs));
    }
    return e;
  }

  std::unique_ptr<Node> parse_and() {
    auto e = parse_shift();
    while (at(Token::Kind::Amp) || id_is("and")) {
      advance();
      if (at(Token::Kind::End)) fail("Expression is incomplete", true);
      auto rhs = parse_shift();
      e = make_bin("and", std::move(e), std::move(rhs));
    }
    return e;
  }

  std::unique_ptr<Node> parse_xor() {
    auto e = parse_and();
    while (id_is("xor")) {
      advance();
      if (at(Token::Kind::End)) fail("Expression is incomplete", true);
      auto rhs = parse_and();
      e = make_bin("xor", std::move(e), std::move(rhs));
    }
    return e;
  }

  std::unique_ptr<Node> parse_or() {
    auto e = parse_xor();
    while (at(Token::Kind::Pipe) || id_is("or")) {
      advance();
      if (at(Token::Kind::End)) fail("Expression is incomplete", true);
      auto rhs = parse_xor();
      e = make_bin("or", std::move(e), std::move(rhs));
    }
    return e;
  }

  std::unique_ptr<Node> parse_expr() {
    auto e = parse_or();
    if (id_is("in") || id_is("to")) {
      if (pos + 1 >= static_cast<int>(tokens.size()) ||
          tokens[static_cast<std::size_t>(pos + 1)].kind == Token::Kind::End) {
        fail("Convert to what? Try 'in cm'", true);
      }
      if (!is_unit_token(pos + 1)) {
        fail("Can't convert to '" + tokens[static_cast<std::size_t>(pos + 1)].text + "'");
      }
      advance();
      UNode unit = parse_unit_expr();
      auto n = std::make_unique<Node>();
      n->kind = Node::Kind::Convert;
      n->begin = e->begin;
      n->unit = std::move(unit);
      n->kids.push_back(std::move(e));
      n->end = n->kids[0]->end;
      e = std::move(n);
    }
    return e;
  }

  std::unique_ptr<Node> parse_line() {
    if (at(Token::Kind::End)) {
      fail("Expression is empty", true);
    }
    if (at(Token::Kind::Id) && pos + 1 < static_cast<int>(tokens.size()) &&
        tokens[static_cast<std::size_t>(pos + 1)].kind == Token::Kind::Eq) {
      const Token name = advance();
      advance();
      if (at(Token::Kind::End)) {
        fail("Expected a value after '='", true);
      }
      if (reserved_word(name.text) || lower_ascii(name.text) == "_" || lower_ascii(name.text) == "total" ||
          lower_ascii(name.text) == "sum" || lower_ascii(name.text) == "average") {
        fail(name.text + " is reserved");
      }
      auto rhs = parse_expr();
      auto n = std::make_unique<Node>();
      n->kind = Node::Kind::Assign;
      n->text = name.text;
      n->begin = name.begin;
      n->end = rhs->end;
      n->kids.push_back(std::move(rhs));
      return n;
    }
    return parse_expr();
  }
};

std::string fixed_places(const mpq_class& q, int frac) {
  const bool neg = q < 0;
  mpq_class v = neg ? mpq_class(-q) : q;
  v.canonicalize();
  mpz_class scale = z_pow_ui(10, static_cast<unsigned long>(frac));
  mpq_class scaled = v * q_from_mpz(scale);
  scaled.canonicalize();
  mpz_class ip;
  mpz_tdiv_q(ip.get_mpz_t(), scaled.get_num_mpz_t(), scaled.get_den_mpz_t());
  mpz_class rem;
  mpz_tdiv_r(rem.get_mpz_t(), scaled.get_num_mpz_t(), scaled.get_den_mpz_t());
  mpz_class den;
  mpz_set(den.get_mpz_t(), scaled.get_den_mpz_t());
  if (rem * 2 >= den) {
    ip += 1;
  }
  std::string digits = ip.get_str();
  if (static_cast<int>(digits.size()) <= frac) {
    digits = std::string(static_cast<std::size_t>(frac + 1 - static_cast<int>(digits.size())), '0') + digits;
  }
  std::string out = digits.substr(0, digits.size() - static_cast<std::size_t>(frac));
  out.push_back('.');
  out += digits.substr(digits.size() - static_cast<std::size_t>(frac));
  if (neg && ip != 0) {
    out = "-" + out;
  }
  return out;
}

}  // namespace

void shift_spans(Node* node, int delta) {
  if (!node || delta == 0) return;
  node->begin += delta;
  node->end += delta;
  node->unit.begin += delta;
  node->unit.end += delta;
  for (UNode& kid : node->unit.kids) {
    kid.begin += delta;
    kid.end += delta;
  }
  for (auto& kid : node->kids) shift_spans(kid.get(), delta);
}

ParseOutput parse_phrase_tree(const PhraseMatch& match, int input_base, int lead) {
  ParseOutput out;
  auto root = std::make_unique<Node>();
  root->kind = Node::Kind::Phrase;
  root->text = match.kind;
  root->begin = 0;
  root->end = 0;
  for (std::size_t i = 0; i < match.parts.size(); ++i) {
    ParseOutput part = parse_expression(match.parts[i], input_base, false);
    if (!part.root) {
      out.error = part.error;
      out.incomplete = part.incomplete;
      const int base = lead + (i < match.begins.size() ? match.begins[i] : 0);
      if (part.error_begin >= 0) {
        out.error_begin = part.error_begin + base;
        out.error_end = part.error_end + base;
      }
      return out;
    }
    const int base = lead + (i < match.begins.size() ? match.begins[i] : 0);
    shift_spans(part.root.get(), base);
    if (i == 0) root->begin = part.root->begin;
    root->end = part.root->end;
    root->kids.push_back(std::move(part.root));
  }
  out.root = std::move(root);
  return out;
}

ParseOutput parse_expression(const std::string& input_in, int input_base, bool phrases) {
  ParseOutput out;
  if (input_base != 2 && input_base != 8 && input_base != 10 && input_base != 16) {
    input_base = 10;
  }
  if (input_in.size() > 100000) {
    out.error = "That input is too long to read";
    return out;
  }
  const std::string input = strip_line_comment(input_in);
  if (phrases && input_base == 10) {
    int lead = 0;
    while (lead < static_cast<int>(input.size()) &&
           std::isspace(static_cast<unsigned char>(input[static_cast<std::size_t>(lead)]))) {
      ++lead;
    }
    PhraseMatch matched = match_phrase(input);
    if (matched.ok) {
      return parse_phrase_tree(matched, input_base, lead);
    }
  }
  LexOut lexed = lex(input, input_base);
  if (!lexed.error.empty()) {
    out.error = lexed.error;
    out.incomplete = lexed.incomplete;
    return out;
  }
  if (trim_copy(input).empty()) {
    out.incomplete = true;
    out.error = "Expression is empty";
    return out;
  }
  try {
    Parser p;
    p.tokens = std::move(lexed.tokens);
    auto root = p.parse_line();
    if (!p.at(Token::Kind::End)) {
      // A trailing equals is the way people finish a line on a keypad.
      if (p.at(Token::Kind::Eq) &&
          p.pos + 1 < static_cast<int>(p.tokens.size()) &&
          p.tokens[static_cast<std::size_t>(p.pos + 1)].kind == Token::Kind::End) {
        // accept
      } else {
        throw Fail("Unexpected '" + p.cur().text + "'");
      }
    }
    out.root = std::move(root);
  } catch (const Fail& e) {
    out.error = e.what();
    out.incomplete = e.incomplete;
    out.error_begin = e.begin;
    out.error_end = e.end;
    out.root.reset();
  }
  return out;
}

std::vector<NumSpan> number_spans(const std::string& input) {
  std::vector<NumSpan> spans;
  LexOut lexed = lex(input);
  for (const Token& t : lexed.tokens) {
    if (t.kind == Token::Kind::Num) {
      spans.push_back(NumSpan{t.begin, t.end});
    }
  }
  return spans;
}

std::string nudge_literal(const std::string& literal, int steps) {
  if (steps == 0 || literal.empty()) {
    return literal;
  }
  try {
    if (literal.size() >= 2 && literal[0] == '0' &&
        (literal[1] == 'x' || literal[1] == 'X' || literal[1] == 'b' || literal[1] == 'B' ||
         literal[1] == 'o' || literal[1] == 'O')) {
      int base = 16;
      if (literal[1] == 'b' || literal[1] == 'B') base = 2;
      if (literal[1] == 'o' || literal[1] == 'O') base = 8;
      mpz_class v;
      if (mpz_set_str(v.get_mpz_t(), literal.c_str() + 2, base) != 0) {
        return literal;
      }
      v += steps;
      const bool neg = v < 0;
      mpz_class mag = neg ? -v : v;
      std::string digits = mag.get_str(base);
      std::string out = std::string(neg ? "-0" : "0") + literal[1] + digits;
      return out;
    }
    int frac = 0;
    const auto epos = literal.find_first_of("eE");
    const std::string mant = epos == std::string::npos ? literal : literal.substr(0, epos);
    const auto dot = mant.find('.');
    if (dot != std::string::npos) {
      frac = static_cast<int>(mant.size() - dot - 1);
    }
    mpq_class v = parse_plain_number(literal);
    if (frac > 0 && epos == std::string::npos) {
      mpq_class step = q_make(1, 1);
      mpz_class scale = z_pow_ui(10, static_cast<unsigned long>(frac));
      step /= q_from_mpz(scale);
      step.canonicalize();
      v += step * steps;
      v.canonicalize();
      return fixed_places(v, frac);
    }
    v += steps;
    v.canonicalize();
    if (mpz_cmp_ui(v.get_den_mpz_t(), 1) == 0) {
      mpz_class n;
      mpz_set(n.get_mpz_t(), v.get_num_mpz_t());
      return n.get_str();
    }
    return v.get_str();
  } catch (...) {
    return literal;
  }
}

std::string nudge_span(const std::string& line, NumSpan span, int steps) {
  if (span.begin < 0 || span.end > static_cast<int>(line.size()) || span.begin >= span.end) {
    return line;
  }
  const std::string lit = line.substr(static_cast<std::size_t>(span.begin),
                                      static_cast<std::size_t>(span.end - span.begin));
  const std::string next = nudge_literal(lit, steps);
  return line.substr(0, static_cast<std::size_t>(span.begin)) + next + line.substr(static_cast<std::size_t>(span.end));
}

std::string canonicalize_bare_hex(const std::string& input) {
  LexOut lexed = lex(input);
  if (!lexed.error.empty()) {
    return input;
  }
  std::string out;
  int cursor = 0;
  bool assign_lhs = lexed.tokens.size() >= 3 && lexed.tokens[0].kind == Token::Kind::Id &&
                    lexed.tokens[1].kind == Token::Kind::Eq;
  for (std::size_t i = 0; i < lexed.tokens.size(); ++i) {
    const Token& t = lexed.tokens[i];
    if (t.kind == Token::Kind::End) {
      break;
    }
    out.append(input, static_cast<std::size_t>(cursor), static_cast<std::size_t>(t.begin - cursor));
    const bool lhs = assign_lhs && i == 0;
    if (!lhs && t.kind == Token::Kind::Id && is_hex_word(t.text) && !reserved_word(t.text)) {
      // Keep a following number from being glued on: `FF 1` is rare.
      const bool next_is_num = i + 1 < lexed.tokens.size() && lexed.tokens[i + 1].kind == Token::Kind::Num;
      if (!next_is_num || month_from_name(t.text) == 0) {
        if (!(month_from_name(t.text) && next_is_num)) {
          out += "0x";
          for (char c : t.text) {
            out.push_back(static_cast<char>(std::toupper(static_cast<unsigned char>(c))));
          }
          cursor = t.end;
          continue;
        }
      }
    }
    out.append(input, static_cast<std::size_t>(t.begin), static_cast<std::size_t>(t.end - t.begin));
    cursor = t.end;
  }
  out.append(input, static_cast<std::size_t>(cursor), std::string::npos);
  return out;
}

std::string canonicalize_input(const std::string& input, int base) {
  if (base != 2 && base != 8 && base != 16) {
    return canonicalize_bare_hex(input);
  }
  LexOut lexed = lex(input, base);
  if (!lexed.error.empty()) return input;
  std::string out;
  int cursor = 0;
  const char* prefix = base == 16 ? "0x" : base == 8 ? "0o" : "0b";
  for (const Token& t : lexed.tokens) {
    if (t.kind == Token::Kind::End) break;
    out.append(input, static_cast<std::size_t>(cursor), static_cast<std::size_t>(t.begin - cursor));
    const bool prefixed = t.text.size() >= 2 && t.text[0] == '0' &&
                          (t.text[1] == 'x' || t.text[1] == 'X' || t.text[1] == 'o' || t.text[1] == 'O' ||
                           t.text[1] == 'b' || t.text[1] == 'B');
    if (t.kind == Token::Kind::Num && !prefixed) {
      out += prefix;
      for (char c : t.text) {
        out.push_back(static_cast<char>(std::toupper(static_cast<unsigned char>(c))));
      }
    } else {
      out.append(input, static_cast<std::size_t>(t.begin), static_cast<std::size_t>(t.end - t.begin));
    }
    cursor = t.end;
  }
  out.append(input, static_cast<std::size_t>(cursor), std::string::npos);
  return out;
}

}  // namespace lc

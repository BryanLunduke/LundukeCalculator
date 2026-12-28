// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 LCOS <lcos@lunduke.com>

#include "paste.hpp"

#include "text.hpp"

#include <cctype>

namespace lc {

namespace {

bool starts_utf8(const std::string& s, std::size_t i, const char* bytes, std::size_t n) {
  if (i + n > s.size()) return false;
  for (std::size_t k = 0; k < n; ++k) {
    if (s[i + k] != bytes[k]) return false;
  }
  return true;
}

// Drops a leading or trailing currency mark or ISO code. Returns false when
// letters remain that are not a currency word.
bool strip_currency(std::string& s) {
  static const char* kCodes[] = {
      "usd", "eur", "gbp", "jpy", "cad", "aud", "chf", "cny", "inr", "sek",
      "nok", "dkk", "krw", "pln", "czk", "huf", "rub", "try", "brl", "mxn",
      "zar", "hkd", "sgd", "nzd", "euro", "euros", "dollar", "dollars",
      "pound", "pounds", "yen", "franc", "francs", nullptr};
  bool hint = false;
  std::string out;
  for (std::size_t i = 0; i < s.size();) {
    const unsigned char c = static_cast<unsigned char>(s[i]);
    if (c == '$') {
      hint = true;
      ++i;
      continue;
    }
    if (starts_utf8(s, i, "\xC2\xA3", 2) || starts_utf8(s, i, "\xC2\xA5", 2) ||
        starts_utf8(s, i, "\xE2\x82\xAC", 3) || starts_utf8(s, i, "\xE2\x82\xA9", 3) ||
        starts_utf8(s, i, "\xE2\x82\xB9", 3) || starts_utf8(s, i, "\xE2\x82\xBD", 3)) {
      hint = true;
      i += (c == 0xC2) ? 2 : 3;
      continue;
    }
    out.push_back(s[i]);
    ++i;
  }
  s = trim_copy(out);
  const std::string low = lower_ascii(s);
  auto strip_word = [&](const char* word) {
    const std::string w(word);
    if (low.size() >= w.size() + 1 && low.compare(0, w.size(), w) == 0 &&
        std::isspace(static_cast<unsigned char>(low[w.size()]))) {
      s = trim_copy(s.substr(w.size()));
      hint = true;
      return true;
    }
    if (low.size() > w.size() && low.compare(low.size() - w.size(), w.size(), w) == 0) {
      const std::size_t at = low.size() - w.size();
      if (at > 0 && std::isspace(static_cast<unsigned char>(low[at - 1]))) {
        s = trim_copy(s.substr(0, s.size() - w.size()));
        hint = true;
        return true;
      }
    }
    return false;
  };
  for (int i = 0; kCodes[i]; ++i) {
    if (strip_word(kCodes[i])) break;
  }
  for (char c : s) {
    const unsigned char u = static_cast<unsigned char>(c);
    if (std::isalpha(u)) return false;
  }
  return hint;
}

bool groups_of_three(const std::string& digits_and_sep, char sep) {
  std::vector<int> lens;
  int cur = 0;
  for (char c : digits_and_sep) {
    if (c == sep) {
      lens.push_back(cur);
      cur = 0;
    } else if (c >= '0' && c <= '9') {
      ++cur;
    } else {
      return false;
    }
  }
  lens.push_back(cur);
  if (lens.size() < 2) return false;
  if (lens[0] < 1 || lens[0] > 3) return false;
  for (std::size_t i = 1; i < lens.size(); ++i) {
    if (lens[i] != 3) return false;
  }
  return true;
}

std::string ascii_group_spaces(const std::string& in) {
  std::string out;
  out.reserve(in.size());
  for (std::size_t i = 0; i < in.size();) {
    if (starts_utf8(in, i, "\xC2\xA0", 2)) {
      out.push_back(' ');
      i += 2;
      continue;
    }
    // Thin space and narrow no-break space are also used as thousands marks.
    if (starts_utf8(in, i, "\xE2\x80\x89", 3) || starts_utf8(in, i, "\xE2\x80\xAF", 3)) {
      out.push_back(' ');
      i += 3;
      continue;
    }
    out.push_back(in[i]);
    ++i;
  }
  return out;
}

bool rewrite_one(const std::string& raw_in, std::string& out, bool& rewrote) {
  rewrote = false;
  std::string s = trim_copy(ascii_group_spaces(raw_in));
  if (s.empty()) return false;
  const bool currency = strip_currency(s);
  s = trim_copy(s);
  if (s.empty()) return false;
  std::size_t i = 0;
  std::string sign;
  if (s[i] == '+' || s[i] == '-') {
    if (s[i] == '-') sign = "-";
    ++i;
  }
  const std::string body = s.substr(i);
  if (body.empty()) return false;
  int commas = 0;
  int dots = 0;
  int spaces = 0;
  for (char c : body) {
    if (c == ',') ++commas;
    else if (c == '.') ++dots;
    else if (c == ' ' || c == '\t' || c == '\'') ++spaces;
    else if (c < '0' || c > '9') return false;
  }
  std::string compact;
  for (char c : body) {
    if (c != ' ' && c != '\t' && c != '\'') compact.push_back(c);
  }
  auto digits_only = [](const std::string& t) {
    std::string d;
    for (char c : t) {
      if (c >= '0' && c <= '9') d.push_back(c);
    }
    return d;
  };
  if (commas > 0 && dots > 0) {
    const char decimal = body.find_last_of(",.") == std::string::npos
                             ? '.'
                             : body[body.find_last_of(",.")];
    const char group = decimal == '.' ? ',' : '.';
    const auto cut = compact.find_last_of(decimal);
    if (cut == std::string::npos || cut == 0) return false;
    const std::string ip = compact.substr(0, cut);
    const std::string fp = compact.substr(cut + 1);
    if (fp.empty() || !groups_of_three(ip, group)) return false;
    for (char c : fp) {
      if (c < '0' || c > '9') return false;
    }
    out = sign + digits_only(ip) + "." + fp;
    rewrote = true;
    return true;
  }
  if (spaces > 0 && commas + dots <= 1) {
    std::string nospace;
    for (char c : body) {
      if (c != ' ' && c != '\t') nospace.push_back(c);
    }
    const char group = ' ';
    std::string spaced;
    for (char c : body) {
      if (c == '\t') spaced.push_back(' ');
      else if (c != '\'') spaced.push_back(c);
    }
    if (commas + dots == 0) {
      if (!groups_of_three(spaced, group)) return false;
      out = sign + digits_only(nospace);
      rewrote = true;
      return true;
    }
    const char decimal = commas ? ',' : '.';
    const auto cut = nospace.find_last_of(decimal);
    std::string ip_src;
    for (char c : body.substr(0, body.find_last_of(decimal))) {
      if (c == '\t') ip_src.push_back(' ');
      else ip_src.push_back(c);
    }
    if (!groups_of_three(ip_src, ' ')) return false;
    const std::string fp = nospace.substr(cut + 1);
    out = sign + digits_only(ip_src) + "." + fp;
    rewrote = true;
    return true;
  }
  if (commas + dots == 0) {
    if (!currency) return false;
    if (compact.empty()) return false;
    out = sign + compact;
    rewrote = true;
    return true;
  }
  const char sep = commas ? ',' : '.';
  const int count = commas + dots;
  if (count >= 2) {
    if (!groups_of_three(compact, sep)) return false;
    out = sign + digits_only(compact);
    rewrote = true;
    return true;
  }
  const auto cut = compact.find(sep);
  if (cut == std::string::npos || cut == 0 || cut + 1 >= compact.size()) return false;
  const std::string ip = compact.substr(0, cut);
  const std::string fp = compact.substr(cut + 1);
  for (char c : ip) {
    if (c < '0' || c > '9') return false;
  }
  for (char c : fp) {
    if (c < '0' || c > '9') return false;
  }
  if (static_cast<int>(fp.size()) != 3) {
    if (sep == ',') {
      out = sign + ip + "." + fp;
      rewrote = true;
      return true;
    }
    if (!currency) return false;
    out = sign + compact;
    rewrote = currency;
    return true;
  }
  // A single comma plus exactly three digits is thousands grouping: 1,234
  // and 12,345 become 1234 and 12345. Two-digit 1,23 stays a decimal rewrite.
  if (sep == ',' && groups_of_three(compact, ',')) {
    out = sign + digits_only(compact);
    rewrote = true;
    return true;
  }
  if (!currency) return false;
  out = sign + ip + fp;
  rewrote = true;
  return true;
}

}  // namespace

std::string fold_paste_padding(const std::string& raw) { return trim_copy(ascii_group_spaces(raw)); }

SmartPaste interpret_paste(const std::string& raw) {
  SmartPaste result;
  std::string text = raw;
  if (!text.empty() && text.back() == '\n') text.pop_back();
  if (!text.empty() && text.back() == '\r') text.pop_back();
  std::vector<std::string> lines;
  std::string cur;
  for (char c : text) {
    if (c == '\n') {
      if (!cur.empty() && cur.back() == '\r') cur.pop_back();
      lines.push_back(cur);
      cur.clear();
    } else {
      cur.push_back(c);
    }
  }
  if (!cur.empty() || lines.empty()) lines.push_back(cur);
  std::vector<std::string> kept;
  for (const std::string& line : lines) {
    if (!trim_copy(line).empty()) kept.push_back(trim_copy(line));
  }
  if (kept.size() >= 2) {
    std::vector<std::string> nums;
    for (const std::string& line : kept) {
      std::string one;
      bool rewrote = false;
      if (!rewrite_one(line, one, rewrote)) {
        std::string plain = trim_copy(ascii_group_spaces(line));
        // A column line is one number: optional leading sign, then digits and
        // grouping or decimal marks. A binary operator inside the line, as in
        // 2+3, is an expression and is left as ordinary paste text.
        bool numeric = !plain.empty();
        std::size_t i = 0;
        if (numeric && (plain[0] == '-' || plain[0] == '+')) i = 1;
        if (i >= plain.size()) numeric = false;
        bool saw_digit = false;
        for (; numeric && i < plain.size(); ++i) {
          const char c = plain[i];
          if (c >= '0' && c <= '9') {
            saw_digit = true;
            continue;
          }
          if (c == '.' || c == ',' || c == ' ' || c == '\t' || c == '\'') continue;
          numeric = false;
        }
        if (!numeric || !saw_digit) return result;
        one = plain;
      }
      nums.push_back(one);
    }
    result.column = true;
    result.numbers = std::move(nums);
    return result;
  }
  if (kept.size() == 1) {
    std::string one;
    bool rewrote = false;
    if (rewrite_one(kept[0], one, rewrote) && rewrote) {
      result.single = true;
      result.text = one;
      result.numbers.push_back(one);
    }
  }
  return result;
}

}  // namespace lc

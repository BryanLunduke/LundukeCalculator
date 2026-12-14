// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 LCOS <lcos@lunduke.com>

#pragma once

#include <cctype>
#include <string>

namespace lc {

inline std::string lower_ascii(std::string s) {
  for (char& c : s) {
    if (c >= 'A' && c <= 'Z') {
      c = static_cast<char>(c - 'A' + 'a');
    }
  }
  return s;
}

inline bool ieq(const std::string& a, const std::string& b) {
  return lower_ascii(a) == lower_ascii(b);
}

inline std::string trim_copy(const std::string& s) {
  std::size_t b = 0;
  while (b < s.size() && std::isspace(static_cast<unsigned char>(s[b]))) {
    ++b;
  }
  std::size_t e = s.size();
  while (e > b && std::isspace(static_cast<unsigned char>(s[e - 1]))) {
    --e;
  }
  return s.substr(b, e - b);
}

inline bool starts_with(const std::string& s, const std::string& p) {
  return s.size() >= p.size() && s.compare(0, p.size(), p) == 0;
}

// A "//" starts a trailing note. The characters before it are the expression.
inline std::string strip_line_comment(const std::string& in) {
  for (std::size_t i = 0; i + 1 < in.size(); ++i) {
    if (in[i] == '/' && in[i + 1] == '/') {
      return in.substr(0, i);
    }
  }
  return in;
}

}  // namespace lc

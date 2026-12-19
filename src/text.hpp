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

// A "//" starts a trailing note only at the beginning of the line or after
// whitespace. "8//2" stays an expression so a doubled slash is not eaten.
inline std::string strip_line_comment(const std::string& in) {
  for (std::size_t i = 0; i + 1 < in.size(); ++i) {
    if (in[i] == '/' && in[i + 1] == '/') {
      if (i == 0 || std::isspace(static_cast<unsigned char>(in[i - 1]))) {
        return in.substr(0, i);
      }
    }
  }
  return in;
}

// Replace ill-formed UTF-8 with U+FFFD so later Pango calls never see it.
inline std::string sanitize_utf8(const std::string& in) {
  std::string out;
  out.reserve(in.size());
  const auto* p = reinterpret_cast<const unsigned char*>(in.data());
  const std::size_t n = in.size();
  std::size_t i = 0;
  auto replacement = [&]() { out.append("\xEF\xBF\xBD"); };
  while (i < n) {
    const unsigned char c = p[i];
    if (c < 0x80) {
      out.push_back(static_cast<char>(c));
      ++i;
      continue;
    }
    int need = 0;
    unsigned int cp = 0;
    if ((c & 0xE0) == 0xC0) {
      need = 1;
      cp = c & 0x1F;
    } else if ((c & 0xF0) == 0xE0) {
      need = 2;
      cp = c & 0x0F;
    } else if ((c & 0xF8) == 0xF0) {
      need = 3;
      cp = c & 0x07;
    } else {
      replacement();
      ++i;
      continue;
    }
    if (i + static_cast<std::size_t>(need) >= n) {
      replacement();
      break;
    }
    bool ok = true;
    for (int k = 1; k <= need; ++k) {
      const unsigned char cc = p[i + static_cast<std::size_t>(k)];
      if ((cc & 0xC0) != 0x80) {
        ok = false;
        break;
      }
      cp = (cp << 6) | (cc & 0x3F);
    }
    const bool overlong = (need == 1 && cp < 0x80) || (need == 2 && cp < 0x800) || (need == 3 && cp < 0x10000);
    const bool bad = !ok || overlong || cp > 0x10FFFF || (cp >= 0xD800 && cp <= 0xDFFF);
    if (bad) {
      replacement();
      ++i;
      continue;
    }
    for (int k = 0; k <= need; ++k) out.push_back(static_cast<char>(p[i + static_cast<std::size_t>(k)]));
    i += static_cast<std::size_t>(need + 1);
  }
  return out;
}

}  // namespace lc

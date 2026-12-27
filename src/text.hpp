// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 LCOS <lcos@lunduke.com>

#pragma once

#include <cctype>
#include <cstdio>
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

// Drop a leading UTF-8 BOM so a saved tape header is still recognized.
inline std::string strip_utf8_bom(std::string s) {
  if (s.size() >= 3 && static_cast<unsigned char>(s[0]) == 0xEF && static_cast<unsigned char>(s[1]) == 0xBB &&
      static_cast<unsigned char>(s[2]) == 0xBF) {
    s.erase(0, 3);
  }
  return s;
}

inline std::string encode_utf8(unsigned int cp) {
  if (cp > 0x10FFFF || (cp >= 0xD800 && cp <= 0xDFFF)) return "";
  std::string out;
  if (cp < 0x80) {
    out.push_back(static_cast<char>(cp));
  } else if (cp < 0x800) {
    out.push_back(static_cast<char>(0xC0 | (cp >> 6)));
    out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
  } else if (cp < 0x10000) {
    out.push_back(static_cast<char>(0xE0 | (cp >> 12)));
    out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
    out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
  } else {
    out.push_back(static_cast<char>(0xF0 | (cp >> 18)));
    out.push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3F)));
    out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
    out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
  }
  return out;
}

// Decode one UTF-8 scalar at i. Returns false for a truncated or ill-formed
// sequence so callers can report the raw byte instead of embedding it.
inline bool decode_utf8_at(const std::string& in, std::size_t i, std::size_t& len, unsigned int& cp) {
  len = 1;
  cp = 0;
  if (i >= in.size()) return false;
  const auto* p = reinterpret_cast<const unsigned char*>(in.data());
  const unsigned char c = p[i];
  if (c < 0x80) {
    cp = c;
    return true;
  }
  int need = 0;
  unsigned int value = 0;
  if ((c & 0xE0) == 0xC0) {
    need = 1;
    value = c & 0x1F;
  } else if ((c & 0xF0) == 0xE0) {
    need = 2;
    value = c & 0x0F;
  } else if ((c & 0xF8) == 0xF0) {
    need = 3;
    value = c & 0x07;
  } else {
    return false;
  }
  if (i + static_cast<std::size_t>(need) >= in.size()) return false;
  for (int k = 1; k <= need; ++k) {
    const unsigned char cc = p[i + static_cast<std::size_t>(k)];
    if ((cc & 0xC0) != 0x80) return false;
    value = (value << 6) | (cc & 0x3F);
  }
  const bool overlong = (need == 1 && value < 0x80) || (need == 2 && value < 0x800) || (need == 3 && value < 0x10000);
  if (overlong || value > 0x10FFFF || (value >= 0xD800 && value <= 0xDFFF)) return false;
  cp = value;
  len = static_cast<std::size_t>(need + 1);
  return true;
}

inline std::string unknown_input_message(const std::string& in, std::size_t i) {
  std::size_t len = 1;
  unsigned int cp = 0;
  if (decode_utf8_at(in, i, len, cp)) {
    // A raw NUL would truncate GTK/Pango C strings, so name the replacement.
    if (cp == 0) return "Unknown character '\xEF\xBF\xBD'";
    return std::string("Unknown character '") + encode_utf8(cp) + "'";
  }
  const unsigned char b = i < in.size() ? static_cast<unsigned char>(in[i]) : 0;
  char buf[32];
  std::snprintf(buf, sizeof(buf), "Unknown byte 0x%02X", b);
  return buf;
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
      // NUL is valid in std::string but truncates GTK/Pango C-string APIs.
      if (c == 0) replacement();
      else out.push_back(static_cast<char>(c));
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

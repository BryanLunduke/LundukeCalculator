// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 LCOS <lcos@lunduke.com>

#include "phrase.hpp"

#include "text.hpp"

#include <cctype>

namespace lc {

namespace {

struct Fold {
  std::string low;
  std::vector<int> map;
  int end_orig = 0;
};

Fold fold_ws(const std::string& s) {
  Fold f;
  f.end_orig = static_cast<int>(s.size());
  bool pending = false;
  for (int i = 0; i < f.end_orig; ++i) {
    const unsigned char c = static_cast<unsigned char>(s[static_cast<std::size_t>(i)]);
    if (std::isspace(c)) {
      if (!f.low.empty()) pending = true;
      continue;
    }
    if (pending) {
      f.map.push_back(i);
      f.low.push_back(' ');
      pending = false;
    }
    char ch = static_cast<char>(c);
    if (ch >= 'A' && ch <= 'Z') ch = static_cast<char>(ch - 'A' + 'a');
    f.map.push_back(i);
    f.low.push_back(ch);
  }
  return f;
}

std::string slice_of(const std::string& s, const Fold& f, int begin, int end) {
  if (begin < 0) begin = 0;
  if (end < begin) end = begin;
  if (begin >= static_cast<int>(f.map.size())) return "";
  const int a = f.map[static_cast<std::size_t>(begin)];
  const int b = end >= static_cast<int>(f.map.size()) ? f.end_orig : f.map[static_cast<std::size_t>(end)];
  if (b < a) return "";
  return trim_copy(s.substr(static_cast<std::size_t>(a), static_cast<std::size_t>(b - a)));
}

int find_here(const std::string& low, const std::string& needle, int from) {
  const auto pos = low.find(needle, static_cast<std::size_t>(from));
  if (pos == std::string::npos) return -1;
  return static_cast<int>(pos);
}

PhraseMatch make(const std::string& kind, const std::string& body, const Fold& f,
                 const std::vector<std::pair<int, int>>& spans) {
  PhraseMatch m;
  m.kind = kind;
  for (const auto& span : spans) {
    const std::string part = slice_of(body, f, span.first, span.second);
    if (part.empty()) return PhraseMatch{};
    m.parts.push_back(part);
    const int orig = span.first >= 0 && span.first < static_cast<int>(f.map.size())
                         ? f.map[static_cast<std::size_t>(span.first)]
                         : 0;
    m.begins.push_back(orig);
  }
  m.ok = !m.parts.empty();
  return m;
}

}  // namespace

PhraseMatch match_phrase(const std::string& body) {
  const std::string trimmed = trim_copy(body);
  if (trimmed.empty()) return {};
  const Fold f = fold_ws(trimmed);
  const std::string& low = f.low;
  const int n = static_cast<int>(low.size());

  if (starts_with(low, "tip ")) {
    const int pct = find_here(low, "% on ", 4);
    if (pct > 4) {
      const int split = find_here(low, " split ", pct + 5);
      if (split > 0) {
        return make("tip", trimmed, f, {{4, pct}, {pct + 5, split}, {split + 7, n}});
      }
      return make("tip", trimmed, f, {{4, pct}, {pct + 5, n}});
    }
  }

  if (starts_with(low, "increase ")) {
    const int by = find_here(low, " by ", 9);
    if (by > 9 && low.back() == '%') {
      return make("increase", trimmed, f, {{9, by}, {by + 4, n - 1}});
    }
  }
  if (starts_with(low, "decrease ")) {
    const int by = find_here(low, " by ", 9);
    if (by > 9 && low.back() == '%') {
      return make("decrease", trimmed, f, {{9, by}, {by + 4, n - 1}});
    }
  }
  if (starts_with(low, "% change from ")) {
    const int to = find_here(low, " to ", 14);
    if (to > 14) {
      return make("change", trimmed, f, {{14, to}, {to + 4, n}});
    }
  }
  if (starts_with(low, "what % of ")) {
    const int is = find_here(low, " is ", 10);
    if (is > 10) {
      return make("whatpct", trimmed, f, {{is + 4, n}, {10, is}});
    }
  }

  const int is_what = find_here(low, " is what % of ", 0);
  if (is_what > 0) {
    return make("whatpct", trimmed, f, {{0, is_what}, {is_what + static_cast<int>(sizeof(" is what % of ") - 1), n}});
  }

  const int of_what = find_here(low, "% of what is ", 0);
  if (of_what > 0) {
    return make("ofwhat", trimmed, f, {{0, of_what}, {of_what + 13, n}});
  }

  const int off = find_here(low, "% off ", 0);
  if (off > 0) {
    return make("off", trimmed, f, {{0, off}, {off + 6, n}});
  }

  const int split = find_here(low, " split ", 0);
  if (split > 0 && find_here(low, " split ", split + 1) < 0) {
    return make("split", trimmed, f, {{0, split}, {split + 7, n}});
  }
  return {};
}

}  // namespace lc

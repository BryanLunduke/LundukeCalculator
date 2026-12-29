// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 LCOS <lcos@lunduke.com>

#pragma once

#include "text.hpp"

#include <string>

namespace lc {

// Howard Hinnant's public-domain civil calendar algorithms.
// Days are counted from 1970-01-01 (that day is 0).

inline long days_from_civil(int y, int m, int d) {
  y -= m <= 2;
  const long era = (y >= 0 ? y : y - 399) / 400;
  const unsigned yoe = static_cast<unsigned>(y - era * 400);
  const unsigned doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + static_cast<unsigned>(d) - 1;
  const unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
  return era * 146097L + static_cast<long>(doe) - 719468L;
}

inline long calendar_min_serial() { return days_from_civil(-9999, 1, 1); }
inline long calendar_max_serial() { return days_from_civil(9999, 12, 31); }
inline bool calendar_serial_ok(long z) {
  return z >= calendar_min_serial() && z <= calendar_max_serial();
}

inline void civil_from_days(long z, int& y, int& m, int& d) {
  z += 719468L;
  const long era = (z >= 0 ? z : z - 146096L) / 146097L;
  const unsigned doe = static_cast<unsigned>(z - era * 146097L);
  const unsigned yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
  const int yy = static_cast<int>(yoe) + static_cast<int>(era * 400);
  const unsigned doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
  const unsigned mp = (5 * doy + 2) / 153;
  const unsigned dd = doy - (153 * mp + 2) / 5 + 1;
  const unsigned mm = mp < 10 ? mp + 3 : mp - 9;
  y = yy + (mm <= 2);
  m = static_cast<int>(mm);
  d = static_cast<int>(dd);
}

inline bool is_leap(int y) {
  return (y % 4 == 0 && y % 100 != 0) || (y % 400 == 0);
}

inline int days_in_month(int y, int m) {
  static const int kDays[] = {0, 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
  if (m < 1 || m > 12) {
    return 0;
  }
  if (m == 2 && is_leap(y)) {
    return 29;
  }
  return kDays[m];
}

inline bool valid_ymd(int y, int m, int d) {
  if (m < 1 || m > 12 || d < 1) {
    return false;
  }
  return d <= days_in_month(y, m);
}

inline const char* month_abbrev(int m) {
  static const char* kName[] = {
      "", "Jan", "Feb", "Mar", "Apr", "May", "Jun",
      "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
  if (m < 1 || m > 12) {
    return "";
  }
  return kName[m];
}

inline const char* month_name(int m) {
  static const char* kName[] = {
      "", "January", "February", "March", "April", "May", "June",
      "July", "August", "September", "October", "November", "December"};
  if (m < 1 || m > 12) {
    return "";
  }
  return kName[m];
}

// 1..12, or 0 when the word is not a month.
inline int month_from_name(const std::string& word) {
  const std::string s = lower_ascii(word);
  static const char* kFull[] = {
      "january", "february", "march", "april", "may", "june",
      "july", "august", "september", "october", "november", "december"};
  static const char* kAbbr[] = {
      "jan", "feb", "mar", "apr", "may", "jun",
      "jul", "aug", "sep", "oct", "nov", "dec"};
  for (int i = 0; i < 12; ++i) {
    if (s == kFull[i] || s == kAbbr[i]) {
      return i + 1;
    }
  }
  return 0;
}

inline std::string format_ymd(int y, int m, int d) {
  return std::string(month_abbrev(m)) + " " + std::to_string(d) + ", " + std::to_string(y);
}

}  // namespace lc

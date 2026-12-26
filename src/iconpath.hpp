// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 LCOS <lcos@lunduke.com>

#pragma once

#include <string>
#include <unistd.h>
#include <vector>

namespace lc {

inline std::string executable_dir() {
  char exe[4096];
  const ssize_t n = ::readlink("/proc/self/exe", exe, sizeof(exe) - 1);
  if (n <= 0) return {};
  exe[n] = '\0';
  std::string dir(exe);
  const auto slash = dir.rfind('/');
  if (slash == std::string::npos) return {};
  dir.resize(slash);
  return dir;
}

// Search the working tree, the configured install prefix, a prefix-relative
// path next to the binary, then the usual system icon directories.
inline std::vector<std::string> app_icon_paths() {
  const char* rel = "icons/hicolor/128x128/apps/org.lunduke.LundukeCalculator.png";
  std::vector<std::string> paths;
  paths.push_back(std::string("data/") + rel);
#ifdef LUNDUKE_CALC_DATADIR
  paths.push_back(std::string(LUNDUKE_CALC_DATADIR) + "/" + rel);
#endif
  const std::string dir = executable_dir();
  if (!dir.empty()) {
    paths.push_back(dir + "/../share/" + rel);
    paths.push_back(dir + "/../data/" + rel);
    paths.push_back(dir + "/../../data/" + rel);
  }
  paths.push_back(std::string("/usr/local/share/") + rel);
  paths.push_back(std::string("/usr/share/") + rel);
  return paths;
}

}  // namespace lc

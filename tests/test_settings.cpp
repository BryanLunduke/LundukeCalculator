// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 LCOS <lcos@lunduke.com>

#include "settings.hpp"

#include <glibmm/fileutils.h>
#include <glibmm/init.h>
#include <glibmm/miscutils.h>

#include <glib.h>

#include <cstdlib>
#include <iostream>
#include <string>

namespace {

int g_failed = 0;

void expect(bool cond, const std::string& msg) {
  if (!cond) {
    std::cerr << "FAIL " << msg << "\n";
    ++g_failed;
  }
}

void write_ini(const std::string& body) {
  g_mkdir_with_parents(lc::config_directory().c_str(), 0700);
  Glib::file_set_contents(lc::settings_path(), body);
}

}  // namespace

int main() {
  char tmpl[] = "/tmp/lc-settings-XXXXXX";
  char* dir = mkdtemp(tmpl);
  if (!dir) {
    std::cerr << "FAIL mkdtemp\n";
    return 1;
  }
  g_setenv("XDG_CONFIG_HOME", dir, TRUE);
  const std::string data = std::string(dir) + "/data";
  g_setenv("XDG_DATA_HOME", data.c_str(), TRUE);
  Glib::init();

  {
    lc::Settings fresh;
    fresh.load();
    expect(!fresh.show_tape, "missing settings file hides the paper tape");
    expect(fresh.faceplate == 0, "fresh launch is Basic");
    expect(fresh.width == 480 && fresh.height == 600, "fresh window hugs the face");
  }
  write_ini("[general]\nwidth=480\nheight=600\n");
  {
    lc::Settings saved;
    saved.load();
    expect(saved.width == 480 && saved.height == 600, "saved 480x600 reloads at 480x600");
  }
  {
    lc::Settings round;
    round.width = 480;
    round.height = 600;
    round.save();
    lc::Settings again;
    again.load();
    expect(again.width == 480 && again.height == 600, "save keeps the fresh face width");
  }
  write_ini("[general]\ndigits=12\nfaceplate=1\n");
  {
    lc::Settings partial;
    partial.load();
    expect(partial.digits == 12, "other keys still load");
    expect(partial.faceplate == 1, "faceplate loads");
    expect(!partial.show_tape, "a file with no tape key hides the paper tape");
  }
  write_ini("[general]\nshow_tape=true\n");
  {
    lc::Settings on;
    on.load();
    expect(on.show_tape, "saved true shows the paper tape");
  }
  write_ini("[general]\nshow_tape=false\n");
  {
    lc::Settings off;
    off.load();
    expect(!off.show_tape, "saved false hides the paper tape");
  }
  {
    lc::Settings round;
    round.show_tape = true;
    round.digits = 8;
    round.save();
    lc::Settings again;
    again.load();
    expect(again.show_tape, "save writes the tape preference");
    expect(again.digits == 8, "save keeps the other settings");
    again.show_tape = false;
    again.save();
    lc::Settings hidden;
    hidden.load();
    expect(!hidden.show_tape, "turning the tape off is remembered");
  }
  if (g_failed) {
    std::cerr << g_failed << " failed\n";
    return 1;
  }
  std::cout << "settings ok\n";
  return 0;
}

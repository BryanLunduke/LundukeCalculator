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
    expect(!fresh.rpn_unlimited, "fresh launch uses the classic 4-level RPN stack");
    expect(fresh.rpn_format == 0, "fresh launch uses Normal RPN display");
    expect(fresh.rpn_places == 4, "fresh launch uses 4 RPN display places");
    expect(fresh.theme == 0, "fresh launch is Classic Dark");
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
    expect(partial.theme == 0, "a file with no theme key stays Classic Dark");
  }
  write_ini("[general]\nfaceplate=4\nrpn_unlimited=true\nword_bits=32\nword_signed=true\nprog_base=16\n");
  {
    lc::Settings prpn;
    prpn.load();
    expect(prpn.faceplate == 4, "saved Programmer RPN mode reloads");
    expect(prpn.rpn_unlimited, "Programmer RPN keeps the unlimited stack flag");
    expect(prpn.word_bits == 32, "Programmer RPN keeps DWORD");
    expect(prpn.word_signed, "Programmer RPN keeps signed words");
    expect(prpn.prog_base == 16, "Programmer RPN keeps hex input");
  }
  write_ini("[general]\nfaceplate=3\nrpn_unlimited=true\nrpn_format=3\nrpn_places=2\n");
  {
    lc::Settings rpn;
    rpn.load();
    expect(rpn.faceplate == 3, "saved RPN mode reloads");
    expect(rpn.rpn_unlimited, "saved unlimited stack reloads");
    expect(rpn.rpn_format == 3, "saved ENG format reloads");
    expect(rpn.rpn_places == 2, "saved RPN places reload");
  }
  write_ini("[general]\ntheme=1\n");
  {
    lc::Settings braun;
    braun.load();
    expect(braun.theme == 1, "saved Braun Light reloads");
    expect(!braun.show_tape, "Braun Light still hides the paper tape by default");
  }
  write_ini("[general]\ntheme=2\n");
  {
    lc::Settings amber;
    amber.load();
    expect(amber.theme == 2, "saved Backlit Amber reloads");
  }
  write_ini("[general]\ntheme=9\n");
  {
    lc::Settings bad;
    bad.load();
    expect(bad.theme == 0, "an invalid theme falls back to Classic Dark");
  }
  write_ini("[general]\ntheme=-3\n");
  {
    lc::Settings neg;
    neg.load();
    expect(neg.theme == 0, "a negative theme falls back to Classic Dark");
  }
  {
    lc::Settings round;
    round.theme = 2;
    round.show_tape = false;
    round.save();
    lc::Settings again;
    again.load();
    expect(again.theme == 2, "save writes the faceplate theme");
    expect(!again.show_tape, "save keeps the paper tape hidden");
  }
  expect(lc::window_min_width(0, false) == 420, "basic hidden tape keeps the 420 px floor");
  expect(lc::window_min_width(1, true) == 420, "scientific with tape keeps the 420 px floor");
  expect(lc::window_min_width(3, true) == 420, "RPN with tape keeps the 420 px floor");
  expect(lc::window_min_width(2, false) == 420, "programmer without tape keeps the 420 px floor");
  expect(lc::window_min_width(2, true) == 740, "programmer with tape needs 740 px");
  expect(lc::face_min_width(2) == 500, "programmer face is 500 px");
  expect(lc::window_min_width(4, true) == 740, "programmer RPN with tape needs 740 px");
  expect(lc::face_min_width(4) == 500, "programmer RPN face is 500 px");
  expect(lc::window_min_width(4, false) == 420, "programmer RPN without tape keeps the 420 px floor");
  {
    lc::Settings split;
    split.faceplate = 3;
    split.paned_basic = 320;
    split.paned_rpn = 280;
    lc::remember_tape_split(split, 360);
    expect(split.paned_rpn == 360, "RPN quit stores paned_rpn");
    expect(split.paned_basic == 320, "RPN quit leaves paned_basic alone");
    split.faceplate = 0;
    lc::remember_tape_split(split, 300);
    expect(split.paned_basic == 300, "basic quit stores paned_basic");
    expect(split.paned_rpn == 360, "basic quit leaves paned_rpn alone");
  }
  write_ini("[general]\npaned_rpn=360\npaned_basic=300\nfaceplate=3\n");
  {
    lc::Settings rpn_split;
    rpn_split.load();
    expect(rpn_split.paned_rpn == 360, "saved paned_rpn reloads");
    expect(rpn_split.paned_basic == 300, "saved paned_basic stays independent of paned_rpn");
  }
  write_ini("[general]\npaned_basic=210\npaned_sci=180\npaned_prog=200\n");
  {
    lc::Settings narrow;
    narrow.load();
    expect(narrow.paned_basic >= 240, "a saved tape width below 240 is raised to 240");
    expect(narrow.paned_sci >= 240, "a saved scientific tape width below 240 is raised to 240");
    expect(narrow.paned_prog >= 240, "a saved programmer tape width below 240 is raised to 240");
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

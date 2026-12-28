// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 LCOS <lcos@lunduke.com>

#include "settings.hpp"

#include <glibmm/fileutils.h>
#include <glibmm/keyfile.h>
#include <glibmm/miscutils.h>

#include <glib.h>

namespace lc {

namespace {

int clamp_int(int v, int lo, int hi) {
  if (v < lo) return lo;
  if (v > hi) return hi;
  return v;
}

}  // namespace

std::string config_directory() {
  return Glib::build_filename(Glib::get_user_config_dir(), "lunduke-calculator");
}

std::string data_directory() {
  return Glib::build_filename(Glib::get_user_data_dir(), "lunduke-calculator");
}

std::string settings_path() {
  return Glib::build_filename(config_directory(), "settings.ini");
}

std::string tape_path() {
  return Glib::build_filename(data_directory(), "tape.txt");
}

void ensure_directories() {
  g_mkdir_with_parents(config_directory().c_str(), 0700);
  g_mkdir_with_parents(data_directory().c_str(), 0700);
}

Options Settings::options() const {
  Options opt;
  opt.digits = clamp_int(digits, 1, 100000);
  opt.fraction = fraction;
  opt.degrees = degrees;
  opt.word_bits = word_bits;
  opt.word_signed = word_signed;
  if (faceplate == 2) {
    opt.programmer = true;
    opt.input_base = prog_base;
    // Bare letter-digits are hex only in hex input base. Decimal programmer
    // mode leaves A–F as names (or units), and the lexer reads hex digits
    // itself when the base is 16.
    opt.bare_hex = prog_base == 16;
  }
  opt.typography_dpi = dpi < 1 ? 96 : dpi;
  opt.em_pixels = em_px < 1 ? 16 : em_px;
  return opt;
}

void Settings::load() {
  const std::string path = settings_path();
  if (!Glib::file_test(path, Glib::FILE_TEST_EXISTS)) {
    return;
  }
  Glib::KeyFile file;
  try {
    if (!file.load_from_file(path, Glib::KEY_FILE_NONE)) {
      return;
    }
  } catch (const Glib::Error&) {
    return;
  }
  auto geti = [&](const char* key, int fallback) {
    try {
      if (file.has_key("general", key)) return file.get_integer("general", key);
    } catch (const Glib::Error&) {
    }
    return fallback;
  };
  auto getb = [&](const char* key, bool fallback) {
    try {
      if (file.has_key("general", key)) return file.get_boolean("general", key);
    } catch (const Glib::Error&) {
    }
    return fallback;
  };
  digits = clamp_int(geti("digits", digits), 1, 100000);
  fraction = getb("fraction", fraction);
  degrees = getb("degrees", degrees);
  faceplate = geti("faceplate", faceplate);
  if (faceplate < 0 || faceplate > 4) faceplate = 0;
  rpn_unlimited = getb("rpn_unlimited", rpn_unlimited);
  rpn_format = clamp_int(geti("rpn_format", rpn_format), 0, 3);
  rpn_places = clamp_int(geti("rpn_places", rpn_places), 0, 16);
  paned_rpn = clamp_int(geti("paned_rpn", paned_rpn), 240, 2000);
  paned_prog_rpn = clamp_int(geti("paned_prog_rpn", paned_prog_rpn), 240, 2000);
  theme = geti("theme", 0);
  if (theme != 1 && theme != 2) theme = 0;
  width = clamp_int(geti("width", width), 420, 4000);
  height = clamp_int(geti("height", height), 480, 3000);
  paned = clamp_int(geti("paned", paned), 240, 2000);
  paned_basic = clamp_int(geti("paned_basic", paned), 240, 2000);
  paned_sci = clamp_int(geti("paned_sci", paned_sci), 240, 2000);
  paned_prog = clamp_int(geti("paned_prog", paned_prog), 240, 2000);
  show_bits = getb("show_bits", show_bits);
  word_bits = geti("word_bits", word_bits);
  if (word_bits != 8 && word_bits != 16 && word_bits != 32 && word_bits != 64) {
    word_bits = 64;
  }
  word_signed = getb("word_signed", word_signed);
  prog_base = geti("prog_base", prog_base);
  if (prog_base != 2 && prog_base != 8 && prog_base != 10 && prog_base != 16) {
    prog_base = 10;
  }
  group_digits = getb("group_digits", group_digits);
  show_tape = getb("show_tape", false);
  dpi = clamp_int(geti("dpi", dpi), 36, 600);
  em_px = clamp_int(geti("em_px", em_px), 1, 256);
  recent.clear();
  for (int i = 1; i <= 8; ++i) {
    const std::string key = "recent" + std::to_string(i);
    try {
      if (file.has_key("general", key)) {
        const std::string path = file.get_string("general", key);
        if (!path.empty()) recent.push_back(path);
      }
    } catch (const Glib::Error&) {
    }
  }
}

int face_min_width(int faceplate) { return programmer_face(faceplate) ? 500 : 400; }

int window_min_width(int faceplate, bool show_tape) {
  if (programmer_face(faceplate) && show_tape) return face_min_width(faceplate) + 240;
  return 420;
}

void remember_tape_split(Settings& settings, int tape_w) {
  if (tape_w < 240) return;
  settings.paned = tape_w;
  if (settings.faceplate == 1) settings.paned_sci = tape_w;
  else if (settings.faceplate == 2) settings.paned_prog = tape_w;
  else if (settings.faceplate == 3) settings.paned_rpn = tape_w;
  else if (settings.faceplate == 4) settings.paned_prog_rpn = tape_w;
  else {
    settings.paned_basic = tape_w;
    settings.paned = tape_w;
  }
}

void Settings::save() const {
  ensure_directories();
  Glib::KeyFile file;
  file.set_integer("general", "digits", digits);
  file.set_boolean("general", "fraction", fraction);
  file.set_boolean("general", "degrees", degrees);
  file.set_integer("general", "faceplate", faceplate);
  file.set_boolean("general", "rpn_unlimited", rpn_unlimited);
  file.set_integer("general", "rpn_format", rpn_format);
  file.set_integer("general", "rpn_places", rpn_places);
  file.set_integer("general", "paned_rpn", paned_rpn);
  file.set_integer("general", "paned_prog_rpn", paned_prog_rpn);
  file.set_integer("general", "theme", theme == 1 || theme == 2 ? theme : 0);
  file.set_integer("general", "width", width);
  file.set_integer("general", "height", height);
  file.set_integer("general", "paned", paned_basic);
  file.set_integer("general", "paned_basic", paned_basic);
  file.set_integer("general", "paned_sci", paned_sci);
  file.set_integer("general", "paned_prog", paned_prog);
  file.set_boolean("general", "show_bits", show_bits);
  file.set_integer("general", "word_bits", word_bits);
  file.set_boolean("general", "word_signed", word_signed);
  file.set_integer("general", "prog_base", prog_base);
  file.set_boolean("general", "group_digits", group_digits);
  file.set_boolean("general", "show_tape", show_tape);
  file.set_integer("general", "dpi", dpi);
  file.set_integer("general", "em_px", em_px);
  for (int i = 0; i < 8; ++i) {
    const std::string key = "recent" + std::to_string(i + 1);
    file.set_string("general", key, i < static_cast<int>(recent.size()) ? recent[static_cast<std::size_t>(i)] : "");
  }
  try {
    file.save_to_file(settings_path());
  } catch (const Glib::Error&) {
  }
}

}  // namespace lc

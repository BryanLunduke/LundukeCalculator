// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 LCOS <lcos@lunduke.com>

#include "iconpath.hpp"
#include "settings.hpp"
#include "theme.hpp"
#include "version.hpp"
#include "window.hpp"

#include <gdk/gdk.h>
#include <gdkmm/pixbuf.h>
#include <glibmm/fileutils.h>
#include <glibmm/main.h>
#include <gtkmm/cssprovider.h>
#include <gtkmm/main.h>
#include <gtkmm/stylecontext.h>
#include <gtkmm/window.h>

#include <fstream>
#include <iostream>
#include <string>
#include <sys/stat.h>
#include <unistd.h>
#include <vector>

namespace {

void load_icon() {
  for (const std::string& path : lc::app_icon_paths()) {
    if (!Glib::file_test(path, Glib::FILE_TEST_EXISTS)) continue;
    try {
      Gtk::Window::set_default_icon(Gdk::Pixbuf::create_from_file(path));
      return;
    } catch (const Glib::Error&) {
    }
  }
}

bool gtk_option(const std::string& arg) {
  static const char* kExact[] = {"--display",
                                 "--screen",
                                 "--name",
                                 "--class",
                                 "--gtk-module",
                                 "--gdk-debug",
                                 "--gdk-no-debug",
                                 "--gtk-debug",
                                 "--gtk-no-debug",
                                 "--g-fatal-warnings",
                                 "--sync",
                                 nullptr};
  for (int i = 0; kExact[i]; ++i) {
    const std::string key(kExact[i]);
    if (arg == key) return true;
    if (arg.size() > key.size() && arg.compare(0, key.size(), key) == 0 && arg[key.size()] == '=') return true;
  }
  return false;
}

bool gtk_option_takes_arg(const std::string& arg) {
  static const char* kNeed[] = {"--display",     "--screen",         "--name",           "--class",
                                "--gtk-module",  "--gdk-debug",      "--gdk-no-debug",  "--gtk-debug",
                                "--gtk-no-debug", nullptr};
  for (int i = 0; kNeed[i]; ++i) {
    if (arg == kNeed[i]) return true;
  }
  return false;
}

int fail_cli(const std::string& message) {
  std::cerr << "lunduke-calculator: " << message << "\nTry 'lunduke-calculator --help'.\n";
  return 1;
}

bool readable_tape_file(const std::string& path) {
  if (path.empty()) return false;
  struct stat st;
  // Follow symlinks so a link to a regular tape still opens. Device nodes,
  // FIFOs, and directories are rejected before any read that could hang.
  if (stat(path.c_str(), &st) != 0) return false;
  if (!S_ISREG(st.st_mode)) return false;
  if (access(path.c_str(), R_OK) != 0) return false;
  std::ifstream in(path);
  return in.good();
}

}  // namespace

int main(int argc, char** argv) {
  const gint64 started = g_get_monotonic_time();
  g_set_prgname("lunduke-calculator");
  gdk_set_allowed_backends("x11");
  // The accessibility bridge waits several seconds when no session bus is
  // running (a bare X server, for example). A normal desktop still gets AT-SPI.
  if (!g_getenv("DBUS_SESSION_BUS_ADDRESS") && !g_getenv("NO_AT_BRIDGE")) {
    g_setenv("NO_AT_BRIDGE", "1", TRUE);
  }

  bool self_test = false;
  bool layout_check = false;
  std::string pdf;
  std::vector<char*> args;
  args.push_back(argv[0]);
  for (int i = 1; i < argc; ++i) {
    const std::string arg = argv[i];
    if (arg == "--self-test") {
      self_test = true;
    } else if (arg == "--layout-check") {
      layout_check = true;
    } else if (arg == "--mode" || arg.compare(0, 7, "--mode=") == 0) {
      std::string mode;
      if (arg == "--mode") {
        if (i + 1 >= argc || argv[i + 1][0] == '-') {
          return fail_cli("--mode requires basic, scientific, programmer, rpn, prog-rpn, or programmer-rpn");
        }
        mode = argv[++i];
      } else {
        mode = arg.substr(7);
      }
      if (mode != "basic" && mode != "scientific" && mode != "programmer" && mode != "rpn" &&
          mode != "prog-rpn" && mode != "programmer-rpn") {
        return fail_cli("--mode requires basic, scientific, programmer, rpn, prog-rpn, or programmer-rpn");
      }
      g_setenv("LUNDUKE_CALC_FACE", mode.c_str(), TRUE);
    } else if (arg == "--export-pdf") {
      if (i + 1 >= argc || argv[i + 1][0] == '-') {
        return fail_cli("--export-pdf requires a file path");
      }
      pdf = argv[++i];
    } else if (arg == "--version") {
      std::cout << LC_VERSION << "\n";
      return 0;
    } else if (arg == "--help") {
      std::cout << "lunduke-calculator " << LC_VERSION
                << "\nA desktop calculator for LCOS.\n\n"
                   "  --version\n  --help\n  --mode basic|scientific|programmer|rpn|prog-rpn|programmer-rpn\n"
                   "  --export-pdf FILE\n  --layout-check\n  [TAPE-FILE]\n";
      return 0;
    } else if (!arg.empty() && arg[0] != '-') {
      if (!readable_tape_file(arg)) {
        std::cerr << "lunduke-calculator: cannot open tape file " << arg << "\n";
        return 1;
      }
      g_setenv("LUNDUKE_CALC_OPEN", arg.c_str(), TRUE);
    } else if (gtk_option(arg)) {
      args.push_back(argv[i]);
      if (gtk_option_takes_arg(arg)) {
        if (i + 1 >= argc) return fail_cli(arg + " requires an argument");
        args.push_back(argv[++i]);
      }
    } else {
      return fail_cli("unknown option " + arg);
    }
  }

  int count = static_cast<int>(args.size());
  char** forwarded = args.data();
  Gtk::Main kit(count, forwarded);
  if (std::getenv("LUNDUKE_CALC_TIMING")) {
    std::cerr << "after_gtk_ms=" << (g_get_monotonic_time() - started) / 1000.0 << "\n";
  }

  load_icon();
  if (std::getenv("LUNDUKE_CALC_TIMING")) {
    std::cerr << "after_icon_ms=" << (g_get_monotonic_time() - started) / 1000.0 << "\n";
  }

  lc::MainWindow window(started, self_test);
  window.show_all();
  lc::install_theme_css();
  window.refit();
  // The first map happens before this stylesheet is installed, so the window
  // can open taller than 600. Apply the saved size again once styles are in.
  Glib::signal_idle().connect_once([&window] { window.refit(); });
  // Theme CSS can change the requisition after the first resize. Apply the
  // saved size once styles have settled so an 800x600 screen is not clipped.
  Glib::signal_timeout().connect_once([&window] { window.refit(); }, 200);
  bool layout_ok = true;
  bool pdf_ok = true;
  if (layout_check) {
    Glib::signal_idle().connect([&window, &layout_ok] {
      std::string why;
      layout_ok = window.check_layout(why);
      if (!layout_ok) std::cerr << why << "\n";
      else std::cout << "layout_ok\n";
      Gtk::Main::quit();
      return false;
    });
  } else if (!pdf.empty() || self_test) {
    Glib::signal_idle().connect([&window, pdf, self_test, &pdf_ok] {
      if (!pdf.empty()) pdf_ok = window.export_pdf(pdf);
      if (self_test || !pdf.empty()) Gtk::Main::quit();
      return false;
    });
  }
  Gtk::Main::run(window);
  if (!pdf_ok) return 1;
  return layout_ok ? 0 : 1;
}

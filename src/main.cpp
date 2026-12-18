// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 LCOS <lcos@lunduke.com>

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

#include <iostream>
#include <string>
#include <vector>

namespace {

const char kCss[] =
    "button.key { font-weight: bold; padding: 1px 2px; min-width: 0; }\n"
    "button.key:hover { box-shadow: inset 0 0 0 1px alpha(@theme_fg_color, 0.35); }\n"
    "button.key:active { box-shadow: inset 0 0 0 1px alpha(@theme_fg_color, 0.55); }\n"
    "button.key-basic { font-size: 13pt; min-height: 32px; min-width: 0; }\n"
    "button.key-sci { font-size: 9pt; min-height: 22px; min-width: 0; }\n"
    "button.key-prog {\n"
    "  font-size: 10pt;\n"
    "  min-height: 32px;\n"
    "  min-width: 0;\n"
    "  padding: 0 1px;\n"
    "  margin: 0;\n"
    "  border-width: 1px;\n"
    "}\n"
    "button.bitcell {\n"
    "  font-family: \"DejaVu Sans Mono\", monospace;\n"
    "  font-size: 9pt;\n"
    "  min-width: 0;\n"
    "  min-height: 18px;\n"
    "  padding: 0;\n"
    "  margin: 0;\n"
    "  border-width: 1px;\n"
    "}\n"
    "button.ascii-cell {\n"
    "  font-size: 11pt;\n"
    "  min-width: 22px;\n"
    "  min-height: 24px;\n"
    "  padding: 0;\n"
    "}\n"
    "label.bit-index {\n"
    "  font-family: \"DejaVu Sans Mono\", monospace;\n"
    "  font-size: 7pt;\n"
    "}\n"
    "label.base-name { font-weight: bold; }\n"
    "button.word-size { min-width: 0; padding: 1px 6px; font-size: 9pt; }\n"
    ".base-selected,\n"
    ".base-selected label {\n"
    "  background-color: @theme_selected_bg_color;\n"
    "  color: @theme_selected_fg_color;\n"
    "}\n"
    "entry.lcd-input {\n"
    "  opacity: 0;\n"
    "  min-height: 1px;\n"
    "  padding: 0;\n"
    "  margin: 0;\n"
    "  border: none;\n"
    "  background: none;\n"
    "  color: transparent;\n"
    "  caret-color: transparent;\n"
    "  box-shadow: none;\n"
    "}\n"
    "label.mono {\n"
    "  font-family: \"DejaVu Sans Mono\", monospace;\n"
    "  font-size: 9pt;\n"
    "}\n";

void load_icon() {
  const char* paths[] = {
      "data/icons/hicolor/128x128/apps/org.lunduke.LundukeCalculator.png",
      "/usr/share/icons/hicolor/128x128/apps/org.lunduke.LundukeCalculator.png",
  };
  for (const char* path : paths) {
    if (!Glib::file_test(path, Glib::FILE_TEST_EXISTS)) continue;
    try {
      Gtk::Window::set_default_icon(Gdk::Pixbuf::create_from_file(path));
      return;
    } catch (const Glib::Error&) {
    }
  }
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
    } else if (arg == "--export-pdf" && i + 1 < argc) {
      pdf = argv[++i];
    } else if (arg == "--version") {
      std::cout << LC_VERSION << "\n";
      return 0;
    } else if (arg == "--help") {
      std::cout << "lunduke-calculator " << LC_VERSION
                << "\nA desktop calculator for LCOS.\n\n"
                   "  --version\n  --help\n  --export-pdf FILE\n  --layout-check\n  [TAPE-FILE]\n";
      return 0;
    } else if (!arg.empty() && arg[0] != '-') {
      g_setenv("LUNDUKE_CALC_OPEN", arg.c_str(), TRUE);
    } else {
      args.push_back(argv[i]);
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
  try {
    auto css = Gtk::CssProvider::create();
    css->load_from_data(kCss);
    if (Gdk::Screen::get_default()) {
      Gtk::StyleContext::add_provider_for_screen(
          Gdk::Screen::get_default(), css, GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
    }
  } catch (const Glib::Error& err) {
    std::cerr << err.what() << "\n";
  }
  window.refit();
  // The first map happens before this stylesheet is installed, so the window
  // can open taller than 600. Apply the saved size again once styles are in.
  Glib::signal_idle().connect_once([&window] { window.refit(); });
  // Theme CSS can change the requisition after the first resize. Apply the
  // saved size once styles have settled so an 800x600 screen is not clipped.
  Glib::signal_timeout().connect_once([&window] { window.refit(); }, 200);
  bool layout_ok = true;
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
    Glib::signal_idle().connect([&window, pdf, self_test] {
      if (!pdf.empty()) window.export_pdf(pdf);
      if (self_test || !pdf.empty()) Gtk::Main::quit();
      return false;
    });
  }
  Gtk::Main::run(window);
  return layout_ok ? 0 : 1;
}

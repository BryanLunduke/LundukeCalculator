# SPDX-License-Identifier: GPL-3.0-or-later

project(
  'lunduke-calculator',
  'cpp',
  version: '1.1.0',
  license: 'GPL-3.0-or-later',
  meson_version: '>=0.56.0',
  default_options: [
    'cpp_std=c++17',
    'warning_level=2',
  ],
)

gmpxx = dependency('gmpxx')
mpfr = dependency('mpfr')
gtkmm = dependency('gtkmm-3.0', version: '>=3.24')

inc = include_directories('src')

engine_src = files(
  'src/value.cpp',
  'src/units.cpp',
  'src/parse.cpp',
  'src/eval.cpp',
  'src/tape.cpp',
)

engine = static_library(
  'lcengine',
  engine_src,
  include_directories: inc,
  dependencies: [gmpxx, mpfr],
)

test_engine = executable(
  'test_engine',
  'tests/test_engine.cpp',
  include_directories: inc,
  link_with: engine,
  dependencies: [gmpxx, mpfr],
)

test('engine', test_engine, timeout: 120)

app_src = files(
  'src/main.cpp',
  'src/window.cpp',
  'src/pretty.cpp',
  'src/tapeview.cpp',
  'src/keypad.cpp',
  'src/settings.cpp',
)

calculator = executable(
  'lunduke-calculator',
  app_src,
  include_directories: inc,
  link_with: engine,
  dependencies: [gmpxx, mpfr, gtkmm],
  install: true,
)

test(
  'self-test',
  calculator,
  args: ['--self-test'],
  timeout: 30,
  env: [
    'LSAN_OPTIONS=suppressions=' + meson.project_source_root() / 'tests/lsan.supp',
  ],
)

install_data(
  'data/org.lunduke.Calculator.desktop',
  install_dir: get_option('datadir') / 'applications',
)
install_data(
  'data/org.lunduke.Calculator.metainfo.xml',
  install_dir: get_option('datadir') / 'metainfo',
)
install_data(
  'data/icons/hicolor/scalable/apps/org.lunduke.Calculator.svg',
  install_dir: get_option('datadir') / 'icons/hicolor/scalable/apps',
)
install_data(
  'data/icons/hicolor/48x48/apps/org.lunduke.Calculator.png',
  install_dir: get_option('datadir') / 'icons/hicolor/48x48/apps',
)
install_data(
  'data/icons/hicolor/128x128/apps/org.lunduke.Calculator.png',
  install_dir: get_option('datadir') / 'icons/hicolor/128x128/apps',
)
install_man('data/lunduke-calculator.1')

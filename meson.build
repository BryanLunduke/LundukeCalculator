# SPDX-License-Identifier: GPL-3.0-or-later

project(
  'lunduke-calculator',
  'cpp',
  version: '1.2.0',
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

thread_dep = dependency('threads')

engine_src = files(
  'src/value.cpp',
  'src/units.cpp',
  'src/phrase.cpp',
  'src/parse.cpp',
  'src/suggest.cpp',
  'src/paste.cpp',
  'src/floatbits.cpp',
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
  'tests/test_12.cpp',
  include_directories: inc,
  link_with: engine,
  dependencies: [gmpxx, mpfr, thread_dep],
)

test('engine', test_engine, timeout: 180)

fuzz_expr = executable(
  'fuzz_expr',
  'tests/fuzz.cpp',
  include_directories: inc,
  link_with: engine,
  dependencies: [gmpxx, mpfr],
)
test('fuzz', fuzz_expr, timeout: 120)

app_src = files(
  'src/main.cpp',
  'src/window.cpp',
  'src/pretty.cpp',
  'src/tapeview.cpp',
  'src/keypad.cpp',
  'src/progface.cpp',
  'src/settings.cpp',
  'src/worker.cpp',
  'src/tools.cpp',
)

calculator = executable(
  'lunduke-calculator',
  app_src,
  include_directories: inc,
  link_with: engine,
  dependencies: [gmpxx, mpfr, gtkmm, thread_dep],
  install: true,
)

lsan = 'LSAN_OPTIONS=suppressions=' + meson.project_source_root() / 'tests/lsan.supp'
test(
  'self-test',
  calculator,
  args: ['--self-test'],
  timeout: 30,
  env: [lsan],
)
test(
  'ui-smoke',
  find_program('sh'),
  args: [meson.current_source_dir() / 'tests/ui_smoke.sh', calculator.full_path()],
  timeout: 40,
  is_parallel: false,
  env: [lsan],
)
test(
  'layout-adwaita',
  calculator,
  args: ['--layout-check'],
  timeout: 60,
  is_parallel: false,
  env: [lsan, 'GTK_THEME=Adwaita'],
)
test(
  'layout-clearlooks',
  calculator,
  args: ['--layout-check'],
  timeout: 60,
  is_parallel: false,
  env: [lsan, 'GTK_THEME=Clearlooks-Phenix'],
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
install_data(
  'data/lunduke-calculator.xml',
  install_dir: get_option('datadir') / 'mime/packages',
)

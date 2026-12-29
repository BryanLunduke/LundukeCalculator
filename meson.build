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

thread_dep = dependency('threads')

datadir = get_option('datadir')
calc_datadir = datadir
if not datadir.startswith('/')
  calc_datadir = get_option('prefix') / datadir
endif

engine_src = files(
  'src/value.cpp',
  'src/units.cpp',
  'src/phrase.cpp',
  'src/parse.cpp',
  'src/suggest.cpp',
  'src/paste.cpp',
  'src/editops.cpp',
  'src/floatbits.cpp',
  'src/eval.cpp',
  'src/tape.cpp',
  'src/rpn.cpp',
  'src/progrpn.cpp',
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

test('engine', test_engine, timeout: 720)

test_rpn = executable(
  'test_rpn',
  'tests/test_rpn.cpp',
  include_directories: inc,
  link_with: engine,
  dependencies: [gmpxx, mpfr, thread_dep],
)
test('rpn', test_rpn, timeout: 60)

test_progrpn = executable(
  'test_progrpn',
  'tests/test_progrpn.cpp',
  include_directories: inc,
  link_with: engine,
  dependencies: [gmpxx, mpfr, thread_dep],
)
test('progrpn', test_progrpn, timeout: 60)

glibmm = dependency('glibmm-2.4')
test_settings = executable(
  'test_settings',
  'tests/test_settings.cpp',
  'src/settings.cpp',
  include_directories: inc,
  dependencies: [glibmm],
)
test('settings', test_settings, timeout: 30)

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
  'src/lcd.cpp',
  'src/tapeview.cpp',
  'src/keypad.cpp',
  'src/progface.cpp',
  'src/settings.cpp',
  'src/theme.cpp',
  'src/facepanel.cpp',
  'src/worker.cpp',
  'src/tools.cpp',
)

calculator = executable(
  'lunduke-calculator',
  app_src,
  include_directories: inc,
  link_with: engine,
  dependencies: [gmpxx, mpfr, gtkmm, thread_dep],
  cpp_args: ['-DLUNDUKE_CALC_DATADIR="' + calc_datadir + '"'],
  install: true,
)

lsan = 'LSAN_OPTIONS=suppressions=' + meson.project_source_root() / 'tests/lsan.supp'
xvfb = find_program('xvfb-run')
test(
  'self-test',
  xvfb,
  args: ['-a', calculator.full_path(), '--self-test'],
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
  xvfb,
  args: [
    '-a',
    'sh',
    '-c',
    'rm -rf "$HOME" && mkdir -p "$HOME" && exec "$1" --layout-check',
    'layout-adwaita',
    calculator.full_path(),
  ],
  timeout: 60,
  is_parallel: false,
  env: [lsan, 'GTK_THEME=Adwaita', 'HOME=/tmp/lc-layout-adwaita', 'LUNDUKE_CALC_NOANIM=1'],
)
test(
  'layout-clearlooks',
  xvfb,
  args: [
    '-a',
    'sh',
    '-c',
    'rm -rf "$HOME" && mkdir -p "$HOME" && exec "$1" --layout-check',
    'layout-clearlooks',
    calculator.full_path(),
  ],
  timeout: 60,
  is_parallel: false,
  env: [lsan, 'GTK_THEME=Clearlooks-Phenix', 'HOME=/tmp/lc-layout-clearlooks', 'LUNDUKE_CALC_NOANIM=1'],
)
test(
  'cli-args',
  find_program('sh'),
  args: [meson.current_source_dir() / 'tests/cli_args.sh', calculator.full_path()],
  timeout: 15,
)
test(
  'session-tapes',
  find_program('sh'),
  args: [meson.current_source_dir() / 'tests/session_tapes.sh', calculator.full_path()],
  timeout: 50,
  is_parallel: false,
  env: [lsan],
)
test(
  'round5',
  find_program('sh'),
  args: [meson.current_source_dir() / 'tests/round5.sh', calculator.full_path()],
  timeout: 90,
  is_parallel: false,
  env: [lsan],
)
test(
  'round6',
  find_program('sh'),
  args: [meson.current_source_dir() / 'tests/round6.sh', calculator.full_path()],
  timeout: 120,
  is_parallel: false,
  env: [lsan],
)
test(
  'round7',
  find_program('sh'),
  args: [meson.current_source_dir() / 'tests/round7.sh', calculator.full_path()],
  timeout: 120,
  is_parallel: false,
  env: [lsan],
)
test(
  'prog-rpn',
  find_program('sh'),
  args: [meson.current_source_dir() / 'tests/prog_rpn.sh', calculator.full_path()],
  timeout: 150,
  is_parallel: false,
  env: [lsan],
)
test(
  'round8',
  find_program('sh'),
  args: [meson.current_source_dir() / 'tests/round8.sh', calculator.full_path()],
  timeout: 300,
  is_parallel: false,
  env: [lsan],
)
test(
  'round9',
  find_program('sh'),
  args: [meson.current_source_dir() / 'tests/round9.sh', calculator.full_path()],
  timeout: 420,
  is_parallel: false,
  env: [lsan],
)
test(
  'tape-workarea',
  find_program('sh'),
  args: [meson.current_source_dir() / 'tests/tape_workarea.sh', calculator.full_path()],
  timeout: 180,
  is_parallel: false,
  env: [lsan],
)
test(
  'tape-xfwm4',
  find_program('sh'),
  args: [meson.current_source_dir() / 'tests/tape_xfwm4.sh', calculator.full_path()],
  timeout: 420,
  is_parallel: false,
  env: [lsan],
)

install_data(
  'data/org.lunduke.LundukeCalculator.desktop',
  install_dir: get_option('datadir') / 'applications',
)
install_data(
  'data/org.lunduke.LundukeCalculator.metainfo.xml',
  install_dir: get_option('datadir') / 'metainfo',
)
install_data(
  'data/icons/hicolor/scalable/apps/org.lunduke.LundukeCalculator.svg',
  install_dir: get_option('datadir') / 'icons/hicolor/scalable/apps',
)
foreach size : ['16', '22', '24', '32', '48', '64', '128', '256', '512']
  install_data(
    'data/icons/hicolor/@0@x@0@/apps/org.lunduke.LundukeCalculator.png'.format(size),
    install_dir: get_option('datadir') / 'icons/hicolor/@0@x@0@/apps'.format(size),
  )
endforeach
install_man('data/lunduke-calculator.1')
install_data(
  'data/lunduke-calculator.xml',
  install_dir: get_option('datadir') / 'mime/packages',
)
install_data(
  'LICENSE',
  install_dir: get_option('datadir') / 'licenses' / 'lunduke-calculator',
)

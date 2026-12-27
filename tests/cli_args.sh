#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# Unknown flags and a missing --export-pdf path must fail before the GUI starts.
set -eu
bin=${1:-}
if [ -z "$bin" ] || [ ! -x "$bin" ]; then
  echo "cli_args: missing calculator binary" >&2
  exit 1
fi

expect_fail() {
  label=$1
  shift
  set +e
  out=$("$bin" "$@" 2>&1)
  status=$?
  set -e
  if [ "$status" -eq 0 ]; then
    echo "cli_args: $label exited 0"
    printf '%s\n' "$out"
    exit 1
  fi
  printf '%s\n' "$out" | grep -F "lunduke-calculator:" >/dev/null || {
    echo "cli_args: $label did not print an error"
    printf '%s\n' "$out"
    exit 1
  }
}

expect_ok() {
  label=$1
  shift
  if ! "$bin" "$@" >/dev/null; then
    echo "cli_args: $label failed"
    exit 1
  fi
}

expect_fail "unknown flag" --bogus
expect_fail "bare export-pdf" --export-pdf
expect_fail "bare mode" --mode
expect_fail "bad mode" --mode algebraic
expect_ok "help" --help
expect_ok "version" --version
expect_fail "missing tape file" /no/such/lunduke-round5.tape
expect_fail "directory tape path" /tmp
echo "cli args ok"

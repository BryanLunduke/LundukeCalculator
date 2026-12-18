#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# Drive the real window under Xvfb and check a few results come back.
set -eu
root=$(CDPATH= cd -- "$(dirname "$0")/.." && pwd)
bin=${1:-"$root/build/lunduke-calculator"}
if [ ! -x "$bin" ]; then
  bin="$root/build-rel/lunduke-calculator"
fi
probe() {
  expr=$1
  want=$2
  home=$(mktemp -d)
  out=$(HOME="$home" xvfb-run -a env LUNDUKE_CALC_SHOW=1 LUNDUKE_CALC_COMMIT="$expr" \
    timeout 8 "$bin" 2>&1 || true)
  rm -rf "$home"
  printf '%s\n' "$out" | grep -F "result=$want" >/dev/null || {
    echo "UI smoke failed for [$expr]"
    printf '%s\n' "$out"
    exit 1
  }
  printf '%s\n' "$out" | grep -F "tape_visible=0" >/dev/null || {
    echo "paper tape was visible on a fresh launch"
    printf '%s\n' "$out"
    exit 1
  }
}
probe '20% off 80' '64'
probe 'tip 18% on 64.20 split 3' '25.252'
echo "ui smoke ok"

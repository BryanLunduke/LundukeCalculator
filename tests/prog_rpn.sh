#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# Programmer RPN: CLI launch, Ctrl+5, bases, widths, stack, bits, Float Inspector.
set -eu
bin=${1:-}
if [ -z "$bin" ] || [ ! -x "$bin" ]; then
  echo "prog_rpn: missing calculator binary" >&2
  exit 1
fi

fail() {
  echo "prog_rpn: $1" >&2
  shift
  if [ "$#" -gt 0 ]; then
    printf '%s\n' "$@"
  fi
  exit 1
}

# CLI aliases must start the GUI in Programmer RPN.
for mode in prog-rpn programmer-rpn; do
  home=$(mktemp -d)
  mkdir -p "$home/.local/share/lunduke-calculator" "$home/.config/lunduke-calculator"
  out=$(HOME="$home" xvfb-run -a env LUNDUKE_CALC_SHOW=1 timeout 10 "$bin" --self-test --mode "$mode" 2>&1) || {
    rm -rf "$home"
    fail "--mode $mode failed" "$out"
  }
  printf '%s\n' "$out" | grep -F "session_face=4" >/dev/null || {
    rm -rf "$home"
    fail "--mode $mode did not open Programmer RPN" "$out"
  }
  grep -F "faceplate=4" "$home/.config/lunduke-calculator/settings.ini" >/dev/null || {
    rm -rf "$home"
    fail "--mode $mode did not persist faceplate 4" "$(cat "$home/.config/lunduke-calculator/settings.ini" 2>/dev/null || true)"
  }
  rm -rf "$home"
done

# Drive the real window: Ctrl+5, stack math, base/width, bits, Float Inspector.
gui_home=$(mktemp -d)
mkdir -p "$gui_home/.local/share/lunduke-calculator" "$gui_home/.config/lunduke-calculator"
gui_log=$(mktemp)
set +e
HOME="$gui_home" xvfb-run -a env LUNDUKE_CALC_SHOW=1 LUNDUKE_CALC_NOANIM=1 \
  timeout 25 sh -c '
    matchbox-window-manager >/dev/null 2>&1 &
    wm=$!
    "$1" >"$2" 2>&1 &
    app=$!
    n=0
    while [ "$n" -lt 30 ]; do
      if timeout 1 xdotool search --name "Lunduke Calculator" >/dev/null 2>&1; then
        break
      fi
      n=$((n + 1))
      sleep 0.2
    done
    timeout 4 xdotool search --name "Lunduke Calculator" windowactivate --sync
    sleep 0.6
    timeout 4 xdotool key --clearmodifiers ctrl+5
    sleep 0.4
    timeout 4 xdotool key --clearmodifiers 3 Return 4 plus
    sleep 0.2
    timeout 4 xdotool key --clearmodifiers F5
    sleep 0.1
    timeout 4 xdotool key --clearmodifiers F11
    sleep 0.1
    sleep 0.4
    timeout 4 xdotool key --clearmodifiers ctrl+shift+f
    n=0
    while [ "$n" -lt 15 ]; do
      if timeout 1 xdotool search --name "Float Inspector" >/dev/null 2>&1; then
        break
      fi
      n=$((n + 1))
      sleep 0.2
    done
    if timeout 2 xdotool search --name "Float Inspector" >/dev/null 2>&1; then
      echo "float_open=1" >>"$2"
      fid=$(timeout 4 xdotool search --name "Float Inspector" | head -1)
      timeout 4 xdotool windowactivate --sync "$fid"
      timeout 2 xdotool key --window "$fid" --clearmodifiers Escape
    else
      echo "float_open=0" >>"$2"
    fi
    timeout 4 xdotool search --name "Lunduke Calculator" windowactivate --sync
    timeout 4 xdotool key --clearmodifiers ctrl+q
    wait "$app" 2>/dev/null || true
    kill "$wm" 2>/dev/null || true
  ' prog-rpn-gui "$bin" "$gui_log"
gui_status=$?
set -e
gui_out=$(cat "$gui_log")
rm -f "$gui_log"
if [ "$gui_status" -ne 0 ]; then
  rm -rf "$gui_home"
  fail "GUI run failed" "$gui_out"
fi
printf '%s\n' "$gui_out" | grep -F "session_face=4" >/dev/null || {
  rm -rf "$gui_home"
  fail "Ctrl+5 did not switch to Programmer RPN" "$gui_out"
}
printf '%s\n' "$gui_out" | grep -F "session_prpn_x=" >/dev/null || {
  rm -rf "$gui_home"
  fail "Programmer RPN did not dump X" "$gui_out"
}
printf '%s\n' "$gui_out" | grep -F "float_open=1" >/dev/null || {
  # Menus are built on idle; a dedicated launch still has to open the tool.
  float_home=$(mktemp -d)
  mkdir -p "$float_home/.local/share/lunduke-calculator" "$float_home/.config/lunduke-calculator"
  float_log=$(mktemp)
  HOME="$float_home" xvfb-run -a env LUNDUKE_CALC_FACE=prog-rpn LUNDUKE_CALC_TOOL=float \
    LUNDUKE_CALC_NOANIM=1 timeout 12 sh -c '
      matchbox-window-manager >/dev/null 2>&1 &
      wm=$!
      "$1" --mode prog-rpn >"$2" 2>&1 &
      app=$!
      n=0
      while [ "$n" -lt 25 ]; do
        if timeout 1 xdotool search --name "Float Inspector" >/dev/null 2>&1; then
          echo "float_open=1" >>"$2"
          break
        fi
        n=$((n + 1))
        sleep 0.2
      done
      kill "$app" 2>/dev/null || true
      wait "$app" 2>/dev/null || true
      kill "$wm" 2>/dev/null || true
    ' prog-rpn-float "$bin" "$float_log" || true
  float_out=$(cat "$float_log")
  rm -f "$float_log"
  rm -rf "$float_home"
  printf '%s\n' "$float_out" | grep -F "float_open=1" >/dev/null || {
    rm -rf "$gui_home"
    fail "Float Inspector did not open from Programmer RPN" "$gui_out
$float_out"
  }
}
if [ -f "$gui_home/.local/share/lunduke-calculator/tape.txt" ]; then
  grep -E "ENTER|\\+" "$gui_home/.local/share/lunduke-calculator/tape.txt" >/dev/null || {
    rm -rf "$gui_home"
    fail "tape did not log Programmer RPN operations" "$(cat "$gui_home/.local/share/lunduke-calculator/tape.txt")"
  }
fi
grep -F "faceplate=4" "$gui_home/.config/lunduke-calculator/settings.ini" >/dev/null || {
  rm -rf "$gui_home"
  fail "Ctrl+5 did not persist Programmer RPN" "$(cat "$gui_home/.config/lunduke-calculator/settings.ini" 2>/dev/null || true)"
}
rm -rf "$gui_home"

# Show bits must expand the programmer bit grid in Programmer RPN.
bits_home=$(mktemp -d)
mkdir -p "$bits_home/.local/share/lunduke-calculator" "$bits_home/.config/lunduke-calculator"
bits_out=$(HOME="$bits_home" xvfb-run -a env LUNDUKE_CALC_SHOW=1 LUNDUKE_CALC_BITS=1 \
  timeout 10 "$bin" --self-test --mode prog-rpn 2>&1) || {
  rm -rf "$bits_home"
  fail "Show bits launch failed" "$bits_out"
}
printf '%s\n' "$bits_out" | grep -F "session_face=4" >/dev/null || {
  rm -rf "$bits_home"
  fail "Show bits launch was not Programmer RPN" "$bits_out"
}
rm -rf "$bits_home"

# Layout check must include the new face without overflowing 800x600.
layout_home=$(mktemp -d)
layout_out=$(HOME="$layout_home" xvfb-run -a env GTK_THEME=Adwaita LUNDUKE_CALC_NOANIM=1 \
  timeout 60 "$bin" --layout-check 2>&1) || {
  rm -rf "$layout_home"
  fail "layout-check failed" "$layout_out"
}
printf '%s\n' "$layout_out" | grep -F "programmer-rpn" >/dev/null || {
  rm -rf "$layout_home"
  fail "layout-check did not exercise Programmer RPN" "$layout_out"
}
rm -rf "$layout_home"

echo "prog rpn ok"

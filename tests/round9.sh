#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# Round 9 regressions: Use these bits 0x00000080, NBSP/BOM paste, sign+NBSP,
# unsigned QWORD SHL 2^63, and unified divide-by-zero wording.
set -eu
bin=${1:-}
if [ -z "$bin" ] || [ ! -x "$bin" ]; then
  echo "round9: missing calculator binary" >&2
  exit 1
fi

fail() {
  echo "round9: $1" >&2
  shift
  if [ "$#" -gt 0 ]; then
    printf '%s\n' "$@"
  fi
  exit 1
}

if ! command -v xclip >/dev/null 2>&1; then
  fail "xclip is required for paste checks"
fi

last_field() {
  printf '%s\n' "$1" | grep -F "$2" | tail -1
}

cliphelp=$(mktemp)
trap 'rm -f "$cliphelp"' EXIT
cat > "$cliphelp" <<'EOF'
set_clipboard() {
  payload=$(mktemp)
  cat > "$payload"
  xclip -selection clipboard < "$payload"
  n=0
  while [ "$n" -lt 50 ]; do
    if timeout 1 xclip -selection clipboard -o 2>/dev/null | cmp -s - "$payload"; then
      rm -f "$payload"
      return 0
    fi
    n=$((n + 1))
    sleep 0.1
  done
  rm -f "$payload"
  echo "round9: clipboard did not take the new contents" >&2
  return 1
}

paste_clipboard() {
  timeout 4 xdotool key --clearmodifiers ctrl+v
  # Poll briefly so a slow ASan paste can land before the next step.
  n=0
  while [ "$n" -lt 12 ]; do
    sleep 0.1
    n=$((n + 1))
  done
}
EOF
export ROUND9_CLIPHELP="$cliphelp"

drive_gui() {
  home=$1
  log=$2
  driver=$3
  extra_env=$4
  mkdir -p "$home/.local/share/lunduke-calculator" "$home/.config/lunduke-calculator"
  # extra_env is a space-separated list of VAR=value pairs.
  # shellcheck disable=SC2086
  HOME="$home" xvfb-run -a --server-args="-screen 0 1600x900x24" \
    env LUNDUKE_CALC_SHOW=1 LUNDUKE_CALC_NOANIM=1 ROUND9_CLIPHELP="$ROUND9_CLIPHELP" $extra_env \
    timeout 90 sh -c '
      matchbox-window-manager >/dev/null 2>&1 &
      wm=$!
      "$1" >"$2" 2>&1 &
      app=$!
      n=0
      while [ "$n" -lt 80 ]; do
        if timeout 1 xdotool search --name "Lunduke Calculator" >/dev/null 2>&1; then
          break
        fi
        n=$((n + 1))
        sleep 0.2
      done
      cid=$(timeout 4 xdotool search --name "Lunduke Calculator" | head -1)
      timeout 4 xdotool windowactivate "$cid" || true
      timeout 4 xdotool windowfocus "$cid" || true
      sleep 1.2
      "$3"
      cid=$(timeout 4 xdotool search --name "Lunduke Calculator" | head -1)
      timeout 4 xdotool windowactivate "$cid" || true
      timeout 4 xdotool windowfocus "$cid" || true
      timeout 4 xdotool key --clearmodifiers ctrl+q || true
      sleep 0.6
      wait "$app" 2>/dev/null || true
      kill "$wm" 2>/dev/null || true
    ' round9-gui "$bin" "$log" "$driver"
}

# Finding 1: Use these bits of float32 0x00000080 from signed BYTE widens to
# DWORD and keeps 128, not -128.
bits_home=$(mktemp -d)
bits_log=$(mktemp)
bits_drv=$(mktemp)
mkdir -p "$bits_home/.config/lunduke-calculator"
cat > "$bits_home/.config/lunduke-calculator/settings.ini" <<'EOF'
[general]
faceplate=4
word_bits=8
word_signed=1
prog_base=10
width=900
height=640
show_tape=false
EOF
cat > "$bits_drv" <<'EOF'
#!/bin/sh
n=0
while [ "$n" -lt 40 ]; do
  if timeout 1 xdotool search --name "Float Inspector" >/dev/null 2>&1; then
    break
  fi
  n=$((n + 1))
  sleep 0.2
done
fid=$(timeout 4 xdotool search --name "Float Inspector" | head -1)
timeout 4 xdotool windowactivate "$fid"
timeout 4 xdotool windowfocus "$fid"
sleep 0.4
# Tab order: float32, Value, Sign, biased exponent, unbiased, mantissa, Use these bits.
timeout 2 xdotool key --window "$fid" --clearmodifiers Tab Tab Tab Tab Tab
timeout 2 xdotool key --window "$fid" --clearmodifiers ctrl+a
timeout 2 xdotool type --window "$fid" --clearmodifiers 0x80
sleep 0.4
eval $(xdotool getwindowgeometry --shell "$fid")
timeout 2 xdotool mousemove --window "$fid" 90 $((HEIGHT - 28)) click 1
sleep 0.6
EOF
chmod +x "$bits_drv"
set +e
drive_gui "$bits_home" "$bits_log" "$bits_drv" \
  "LUNDUKE_CALC_FACE=prog-rpn LUNDUKE_CALC_TOOL=float LUNDUKE_CALC_WORD=8"
bits_status=$?
set -e
bits_out=$(cat "$bits_log")
rm -f "$bits_log" "$bits_drv"
if [ "$bits_status" -ne 0 ]; then
  rm -rf "$bits_home"
  fail "Use these bits GUI run failed" "$bits_out"
fi
xbits=$(last_field "$bits_out" "session_prpn_x=")
wbits=$(last_field "$bits_out" "session_word_bits=")
if [ "$xbits" != "session_prpn_x=128" ]; then
  rm -rf "$bits_home"
  fail "Use these bits 0x00000080 did not leave X=128" "$bits_out"
fi
if [ "$wbits" != "session_word_bits=32" ]; then
  rm -rf "$bits_home"
  fail "Use these bits 0x00000080 did not widen BYTE to DWORD" "$bits_out"
fi
rm -rf "$bits_home"

# Classic Programmer uses the same inspector path.
classic_home=$(mktemp -d)
classic_log=$(mktemp)
classic_drv=$(mktemp)
mkdir -p "$classic_home/.config/lunduke-calculator"
cat > "$classic_home/.config/lunduke-calculator/settings.ini" <<'EOF'
[general]
faceplate=2
word_bits=8
word_signed=1
prog_base=10
width=900
height=640
show_tape=false
EOF
cat > "$classic_drv" <<'EOF'
#!/bin/sh
n=0
while [ "$n" -lt 40 ]; do
  if timeout 1 xdotool search --name "Float Inspector" >/dev/null 2>&1; then
    break
  fi
  n=$((n + 1))
  sleep 0.2
done
fid=$(timeout 4 xdotool search --name "Float Inspector" | head -1)
timeout 4 xdotool windowactivate "$fid"
timeout 4 xdotool windowfocus "$fid"
sleep 0.4
timeout 2 xdotool key --window "$fid" --clearmodifiers Tab Tab Tab Tab Tab
timeout 2 xdotool key --window "$fid" --clearmodifiers ctrl+a
timeout 2 xdotool type --window "$fid" --clearmodifiers 0x80
sleep 0.4
eval $(xdotool getwindowgeometry --shell "$fid")
timeout 2 xdotool mousemove --window "$fid" 90 $((HEIGHT - 28)) click 1
sleep 0.5
cid=$(timeout 4 xdotool search --name "Lunduke Calculator" | head -1)
timeout 4 xdotool windowactivate "$cid"
timeout 4 xdotool windowfocus "$cid"
timeout 2 xdotool key --clearmodifiers Return
sleep 0.5
EOF
chmod +x "$classic_drv"
set +e
drive_gui "$classic_home" "$classic_log" "$classic_drv" \
  "LUNDUKE_CALC_FACE=programmer LUNDUKE_CALC_TOOL=float LUNDUKE_CALC_WORD=8"
classic_status=$?
set -e
classic_out=$(cat "$classic_log")
rm -f "$classic_log" "$classic_drv"
if [ "$classic_status" -ne 0 ]; then
  rm -rf "$classic_home"
  fail "classic Use these bits GUI run failed" "$classic_out"
fi
wclassic=$(last_field "$classic_out" "session_word_bits=")
if [ "$wclassic" != "session_word_bits=32" ]; then
  rm -rf "$classic_home"
  fail "classic Use these bits 0x00000080 did not widen BYTE to DWORD" "$classic_out"
fi
printf '%s\n' "$classic_out" | grep -F "result=128" >/dev/null || {
  rm -rf "$classic_home"
  fail "classic Use these bits 0x00000080 did not store 128" "$classic_out"
}
rm -rf "$classic_home"

paste_nbsp() {
  face=$1
  envface=$2
  label=$3
  home=$(mktemp -d)
  log=$(mktemp)
  drv=$(mktemp)
  mkdir -p "$home/.config/lunduke-calculator"
  cat > "$home/.config/lunduke-calculator/settings.ini" <<EOF
[general]
faceplate=$face
word_bits=64
word_signed=0
prog_base=10
width=900
height=640
show_tape=false
EOF
  cat > "$drv" <<'EOF'
#!/bin/sh
. "$ROUND9_CLIPHELP"
printf '\302\24042\302\240' | set_clipboard
paste_clipboard
timeout 4 xdotool key --clearmodifiers Return
sleep 0.5
EOF
  chmod +x "$drv"
  set +e
  drive_gui "$home" "$log" "$drv" "LUNDUKE_CALC_FACE=$envface"
  status=$?
  set -e
  out=$(cat "$log")
  rm -f "$log" "$drv"
  if [ "$status" -ne 0 ]; then
    rm -rf "$home"
    fail "$label NBSP paste GUI run failed" "$out"
  fi
  printf '%s\n' "$out"
  rm -rf "$home"
}

basic_out=$(paste_nbsp 0 basic "Basic")
printf '%s\n' "$basic_out" | grep -F "result=42" >/dev/null || fail "Basic NBSP paste did not yield 42" "$basic_out"

sci_out=$(paste_nbsp 1 scientific "Scientific")
printf '%s\n' "$sci_out" | grep -F "result=42" >/dev/null || fail "Scientific NBSP paste did not yield 42" "$sci_out"

prog_out=$(paste_nbsp 2 programmer "Programmer")
printf '%s\n' "$prog_out" | grep -F "result=42" >/dev/null || fail "Programmer NBSP paste did not yield 42" "$prog_out"

rpn_home=$(mktemp -d)
rpn_log=$(mktemp)
rpn_drv=$(mktemp)
mkdir -p "$rpn_home/.config/lunduke-calculator"
cat > "$rpn_home/.config/lunduke-calculator/settings.ini" <<'EOF'
[general]
faceplate=3
width=900
height=640
show_tape=false
EOF
cat > "$rpn_drv" <<'EOF'
#!/bin/sh
. "$ROUND9_CLIPHELP"
printf '\302\24042\302\240' | set_clipboard
paste_clipboard
EOF
chmod +x "$rpn_drv"
set +e
drive_gui "$rpn_home" "$rpn_log" "$rpn_drv" "LUNDUKE_CALC_FACE=rpn"
rpn_status=$?
set -e
rpn_out=$(cat "$rpn_log")
rm -f "$rpn_log" "$rpn_drv"
if [ "$rpn_status" -ne 0 ]; then
  rm -rf "$rpn_home"
  fail "RPN NBSP paste GUI run failed" "$rpn_out"
fi
rpnx=$(last_field "$rpn_out" "session_rpnx0=")
if [ "$rpnx" != "session_rpnx0=42" ]; then
  rm -rf "$rpn_home"
  fail "RPN NBSP paste did not leave X=42" "$rpn_out"
fi
rm -rf "$rpn_home"

prpn_home=$(mktemp -d)
prpn_log=$(mktemp)
prpn_drv=$(mktemp)
mkdir -p "$prpn_home/.config/lunduke-calculator"
cat > "$prpn_home/.config/lunduke-calculator/settings.ini" <<'EOF'
[general]
faceplate=4
word_bits=64
word_signed=1
prog_base=10
width=900
height=640
show_tape=false
EOF
cat > "$prpn_drv" <<'EOF'
#!/bin/sh
. "$ROUND9_CLIPHELP"
printf '\302\24042\302\240' | set_clipboard
paste_clipboard
printf '+\302\24042' | set_clipboard
paste_clipboard
printf -- '-\302\2400xFF' | set_clipboard
paste_clipboard
EOF
chmod +x "$prpn_drv"
set +e
drive_gui "$prpn_home" "$prpn_log" "$prpn_drv" "LUNDUKE_CALC_FACE=prog-rpn"
prpn_status=$?
set -e
prpn_out=$(cat "$prpn_log")
rm -f "$prpn_log" "$prpn_drv"
if [ "$prpn_status" -ne 0 ]; then
  rm -rf "$prpn_home"
  fail "Programmer RPN NBSP paste GUI run failed" "$prpn_out"
fi
px=$(last_field "$prpn_out" "session_prpn_x=")
py=$(last_field "$prpn_out" "session_prpn_y=")
perr=$(last_field "$prpn_out" "session_prpn_error=")
if [ -n "$perr" ]; then
  rm -rf "$prpn_home"
  fail "Programmer RPN NBSP paste reported an error" "$prpn_out"
fi
if [ "$px" != "session_prpn_x=-255" ]; then
  rm -rf "$prpn_home"
  fail "paste - NBSP 0xFF did not land in X" "$prpn_out"
fi
if [ "$py" != "session_prpn_y=42" ]; then
  rm -rf "$prpn_home"
  fail "paste + NBSP 42 did not stay on the stack" "$prpn_out"
fi
rm -rf "$prpn_home"

bom_home=$(mktemp -d)
bom_log=$(mktemp)
bom_drv=$(mktemp)
mkdir -p "$bom_home/.config/lunduke-calculator"
cat > "$bom_home/.config/lunduke-calculator/settings.ini" <<'EOF'
[general]
faceplate=0
width=900
height=640
show_tape=false
EOF
cat > "$bom_drv" <<'EOF'
#!/bin/sh
. "$ROUND9_CLIPHELP"
printf '\357\273\27742' | set_clipboard
paste_clipboard
timeout 4 xdotool key --clearmodifiers Return
sleep 0.5
EOF
chmod +x "$bom_drv"
set +e
drive_gui "$bom_home" "$bom_log" "$bom_drv" "LUNDUKE_CALC_FACE=basic"
bom_status=$?
set -e
bom_out=$(cat "$bom_log")
rm -f "$bom_log" "$bom_drv"
if [ "$bom_status" -ne 0 ]; then
  rm -rf "$bom_home"
  fail "Basic BOM paste GUI run failed" "$bom_out"
fi
printf '%s\n' "$bom_out" | grep -F "result=42" >/dev/null || {
  rm -rf "$bom_home"
  fail "Basic BOM paste did not yield 42" "$bom_out"
}
rm -rf "$bom_home"

pbom_home=$(mktemp -d)
pbom_log=$(mktemp)
pbom_drv=$(mktemp)
mkdir -p "$pbom_home/.config/lunduke-calculator"
cat > "$pbom_home/.config/lunduke-calculator/settings.ini" <<'EOF'
[general]
faceplate=4
word_bits=64
word_signed=0
prog_base=10
width=900
height=640
show_tape=false
EOF
cat > "$pbom_drv" <<'EOF'
#!/bin/sh
. "$ROUND9_CLIPHELP"
printf '\357\273\27742' | set_clipboard
paste_clipboard
EOF
chmod +x "$pbom_drv"
set +e
drive_gui "$pbom_home" "$pbom_log" "$pbom_drv" "LUNDUKE_CALC_FACE=prog-rpn"
pbom_status=$?
set -e
pbom_out=$(cat "$pbom_log")
rm -f "$pbom_log" "$pbom_drv"
if [ "$pbom_status" -ne 0 ]; then
  rm -rf "$pbom_home"
  fail "Programmer RPN BOM paste GUI run failed" "$pbom_out"
fi
pbx=$(last_field "$pbom_out" "session_prpn_x=")
if [ "$pbx" != "session_prpn_x=42" ]; then
  rm -rf "$pbom_home"
  fail "Programmer RPN BOM paste did not leave X=42" "$pbom_out"
fi
rm -rf "$pbom_home"

# Finding 6: unsigned QWORD 1 SHL 2^63 yields 0.
shl_home=$(mktemp -d)
shl_log=$(mktemp)
shl_drv=$(mktemp)
mkdir -p "$shl_home/.config/lunduke-calculator"
cat > "$shl_home/.config/lunduke-calculator/settings.ini" <<'EOF'
[general]
faceplate=4
word_bits=64
word_signed=0
prog_base=10
width=980
height=680
show_tape=false
EOF
cat > "$shl_drv" <<'EOF'
#!/bin/sh
. "$ROUND9_CLIPHELP"
timeout 4 xdotool key --clearmodifiers 1 Return
sleep 0.4
printf '9223372036854775808' | set_clipboard
paste_clipboard
sid=$(timeout 4 xdotool search --name "Lunduke Calculator" | head -1)
eval $(xdotool getwindowgeometry --shell "$sid")
# SHL is column 4 of 6 on the second programmer-RPN pad row.
shl_x=$((WIDTH * 75 / 100))
shl_y=$((HEIGHT * 50 / 100))
timeout 2 xdotool mousemove --window "$sid" "$shl_x" "$shl_y" click 1
sleep 0.5
EOF
chmod +x "$shl_drv"
set +e
drive_gui "$shl_home" "$shl_log" "$shl_drv" "LUNDUKE_CALC_FACE=prog-rpn"
shl_status=$?
set -e
shl_out=$(cat "$shl_log")
rm -f "$shl_log" "$shl_drv"
if [ "$shl_status" -ne 0 ]; then
  rm -rf "$shl_home"
  fail "SHL 2^63 GUI run failed" "$shl_out"
fi
shlx=$(last_field "$shl_out" "session_prpn_x=")
shlerr=$(last_field "$shl_out" "session_prpn_error=")
if [ -n "$shlerr" ]; then
  rm -rf "$shl_home"
  fail "1 SHL 2^63 reported an error" "$shl_out"
fi
if [ "$shlx" != "session_prpn_x=0" ]; then
  rm -rf "$shl_home"
  fail "1 SHL 2^63 did not yield 0" "$shl_out"
fi
rm -rf "$shl_home"

# Finding 9: Programmer RPN divide by zero uses the algebraic wording.
div_home=$(mktemp -d)
div_log=$(mktemp)
div_drv=$(mktemp)
mkdir -p "$div_home/.config/lunduke-calculator"
cat > "$div_home/.config/lunduke-calculator/settings.ini" <<'EOF'
[general]
faceplate=4
word_bits=64
word_signed=0
prog_base=10
width=900
height=640
show_tape=false
EOF
cat > "$div_drv" <<'EOF'
#!/bin/sh
timeout 4 xdotool key --clearmodifiers 1 Return 0
sleep 0.4
timeout 4 xdotool key --clearmodifiers slash
sleep 0.5
EOF
chmod +x "$div_drv"
set +e
drive_gui "$div_home" "$div_log" "$div_drv" "LUNDUKE_CALC_FACE=prog-rpn"
div_status=$?
set -e
div_out=$(cat "$div_log")
rm -f "$div_log" "$div_drv"
if [ "$div_status" -ne 0 ]; then
  rm -rf "$div_home"
  fail "divide-by-zero GUI run failed" "$div_out"
fi
derr=$(last_field "$div_out" "session_prpn_error=")
if [ "$derr" != "session_prpn_error=Division by zero" ]; then
  rm -rf "$div_home"
  fail "divide by zero did not use the unified wording" "$div_out"
fi
rm -rf "$div_home"

echo "round9 ok"

#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# Round 8 regressions: Use these bits, negative shifts, tape on a tight screen,
# Programmer RPN paste overflow/signs, and CHS/swap shortcuts.
set -eu
bin=${1:-}
if [ -z "$bin" ] || [ ! -x "$bin" ]; then
  echo "round8: missing calculator binary" >&2
  exit 1
fi

fail() {
  echo "round8: $1" >&2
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

drive_gui() {
  home=$1
  log=$2
  driver=$3
  extra_env=$4
  mkdir -p "$home/.local/share/lunduke-calculator" "$home/.config/lunduke-calculator"
  # extra_env is a space-separated list of VAR=value pairs.
  # shellcheck disable=SC2086
  HOME="$home" xvfb-run -a --server-args="-screen 0 1600x900x24" \
    env LUNDUKE_CALC_SHOW=1 LUNDUKE_CALC_NOANIM=1 $extra_env \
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
      sleep 1.5
      "$3"
      cid=$(timeout 4 xdotool search --name "Lunduke Calculator" | head -1)
      timeout 4 xdotool windowactivate "$cid" || true
      timeout 4 xdotool windowfocus "$cid" || true
      timeout 4 xdotool key --clearmodifiers ctrl+q || true
      sleep 0.6
      wait "$app" 2>/dev/null || true
      kill "$wm" 2>/dev/null || true
    ' round8-gui "$bin" "$log" "$driver"
}

check_tape() {
  label=$1
  out=$2
  mapped=$(last_field "$out" "session_tape_mapped=")
  if [ "$mapped" != "session_tape_mapped=1" ]; then
    fail "$label tape was not mapped" "$out"
  fi
  tape_line=$(last_field "$out" "session_tape_w=")
  tape_w=${tape_line#session_tape_w=}
  if [ -z "$tape_w" ] || [ "$tape_w" -lt 240 ]; then
    fail "$label tape width is ${tape_w:-missing}" "$out"
  fi
}

# Bug 6: n / _ CHS and s swap in Programmer RPN. HEX A-F stay digits.
keys_home=$(mktemp -d)
keys_log=$(mktemp)
keys_drv=$(mktemp)
cat > "$keys_drv" <<'EOF'
#!/bin/sh
timeout 4 xdotool key --clearmodifiers ctrl+5
sleep 0.3
timeout 4 xdotool key --clearmodifiers 1 Return 2 s
sleep 0.15
timeout 4 xdotool key --clearmodifiers F5
sleep 0.1
timeout 4 xdotool key --clearmodifiers a
sleep 0.1
timeout 4 xdotool key --clearmodifiers s
sleep 0.15
timeout 4 xdotool key --clearmodifiers F6
sleep 0.1
timeout 4 xdotool key --clearmodifiers 3 n
sleep 0.15
EOF
chmod +x "$keys_drv"
set +e
drive_gui "$keys_home" "$keys_log" "$keys_drv" "LUNDUKE_CALC_FACE=prog-rpn"
keys_status=$?
set -e
keys_out=$(cat "$keys_log")
rm -f "$keys_log" "$keys_drv"
if [ "$keys_status" -ne 0 ]; then
  rm -rf "$keys_home"
  fail "shortcut GUI run failed" "$keys_out"
fi
face=$(last_field "$keys_out" "session_face=")
if [ "$face" != "session_face=4" ]; then
  rm -rf "$keys_home"
  fail "shortcut run was not Programmer RPN" "$keys_out"
fi
# 1 ENTER 2 s leaves X=1. HEX A then s leaves X=1. DEC 3 CHS on unsigned QWORD
# is 2^64-3.
xnow=$(last_field "$keys_out" "session_prpn_x=")
if [ "$xnow" != "session_prpn_x=18446744073709551613" ]; then
  rm -rf "$keys_home"
  fail "n/s shortcuts did not produce CHS 3" "$keys_out"
fi
rm -rf "$keys_home"

# Bug 1: Use these bits from BYTE with float32 1.0 widens to DWORD.
bits_home=$(mktemp -d)
bits_log=$(mktemp)
bits_drv=$(mktemp)
mkdir -p "$bits_home/.config/lunduke-calculator"
cat > "$bits_home/.config/lunduke-calculator/settings.ini" <<'EOF'
[general]
faceplate=4
word_bits=8
word_signed=0
prog_base=16
width=900
height=640
show_tape=false
EOF
cat > "$bits_drv" <<'EOF'
#!/bin/sh
n=0
while [ "$n" -lt 20 ]; do
  if timeout 1 xdotool search --name "Float Inspector" >/dev/null 2>&1; then
    break
  fi
  n=$((n + 1))
  sleep 0.2
done
fid=$(timeout 4 xdotool search --name "Float Inspector" | head -1)
timeout 4 xdotool windowactivate "$fid"
timeout 4 xdotool windowfocus "$fid"
sleep 0.2
# Tab order: float32, Value, Sign, biased exponent, unbiased, mantissa, Use these bits.
timeout 2 xdotool key --clearmodifiers Tab Tab Tab
timeout 2 xdotool key --clearmodifiers ctrl+a
timeout 2 xdotool type --clearmodifiers 127
timeout 2 xdotool key --clearmodifiers Tab Tab Tab Tab
timeout 2 xdotool key --clearmodifiers space
sleep 0.4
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
if [ "$xbits" != "session_prpn_x=3F800000" ]; then
  rm -rf "$bits_home"
  fail "Use these bits did not put float32 1.0 into X" "$bits_out"
fi
if [ "$wbits" != "session_word_bits=32" ]; then
  rm -rf "$bits_home"
  fail "Use these bits did not widen BYTE to DWORD" "$bits_out"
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
word_signed=0
prog_base=16
width=900
height=640
show_tape=false
EOF
cat > "$classic_drv" <<'EOF'
#!/bin/sh
n=0
while [ "$n" -lt 20 ]; do
  if timeout 1 xdotool search --name "Float Inspector" >/dev/null 2>&1; then
    break
  fi
  n=$((n + 1))
  sleep 0.2
done
fid=$(timeout 4 xdotool search --name "Float Inspector" | head -1)
timeout 4 xdotool windowactivate "$fid"
timeout 4 xdotool windowfocus "$fid"
sleep 0.2
timeout 2 xdotool key --clearmodifiers Tab Tab Tab
timeout 2 xdotool key --clearmodifiers ctrl+a
timeout 2 xdotool type --clearmodifiers 127
timeout 2 xdotool key --clearmodifiers Tab Tab Tab Tab
timeout 2 xdotool key --clearmodifiers space
sleep 0.4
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
  fail "classic Use these bits did not widen BYTE to DWORD" "$classic_out"
fi
rm -rf "$classic_home"

# Bug 2: 1 ENTER 1 CHS SHL in signed BYTE keeps the stack and reports the error.
shift_home=$(mktemp -d)
shift_log=$(mktemp)
shift_drv=$(mktemp)
mkdir -p "$shift_home/.config/lunduke-calculator"
cat > "$shift_home/.config/lunduke-calculator/settings.ini" <<'EOF'
[general]
faceplate=4
word_bits=8
word_signed=1
prog_base=10
width=980
height=680
show_tape=false
EOF
cat > "$shift_drv" <<'EOF'
#!/bin/sh
timeout 4 xdotool key --clearmodifiers 1 Return 1 n
sleep 0.2
sid=$(timeout 4 xdotool search --name "Lunduke Calculator" | head -1)
eval $(xdotool getwindowgeometry --shell "$sid")
# SHL is column 4 of 6 on the second programmer-RPN pad row.
shl_x=$((WIDTH * 75 / 100))
shl_y=$((HEIGHT * 42 / 100))
timeout 2 xdotool mousemove --window "$sid" "$shl_x" "$shl_y" click 1
sleep 0.25
EOF
chmod +x "$shift_drv"
set +e
drive_gui "$shift_home" "$shift_log" "$shift_drv" \
  "LUNDUKE_CALC_FACE=prog-rpn LUNDUKE_CALC_WORD=8"
shift_status=$?
set -e
shift_out=$(cat "$shift_log")
rm -f "$shift_log" "$shift_drv"
if [ "$shift_status" -ne 0 ]; then
  rm -rf "$shift_home"
  fail "negative shift GUI run failed" "$shift_out"
fi
sx=$(last_field "$shift_out" "session_prpn_x=")
sy=$(last_field "$shift_out" "session_prpn_y=")
serr=$(last_field "$shift_out" "session_prpn_error=")
if [ "$sx" != "session_prpn_x=-1" ] || [ "$sy" != "session_prpn_y=1" ]; then
  rm -rf "$shift_home"
  fail "negative shift did not keep X=-1 and Y=1" "$shift_out"
fi
if [ "$serr" != "session_prpn_error=Shift by a negative count isn't supported" ]; then
  rm -rf "$shift_home"
  fail "negative shift did not report the algebraic error" "$shift_out"
fi
rm -rf "$shift_home"

# Bugs 4, 5, 7: paste overflow, leading +, and -0xFF.
paste_home=$(mktemp -d)
paste_log=$(mktemp)
paste_drv=$(mktemp)
mkdir -p "$paste_home/.config/lunduke-calculator"
cat > "$paste_home/.config/lunduke-calculator/settings.ini" <<'EOF'
[general]
faceplate=4
word_bits=8
word_signed=0
prog_base=10
width=900
height=640
show_tape=false
EOF
cat > "$paste_drv" <<'EOF'
#!/bin/sh
printf 999 | xclip -selection clipboard
timeout 4 xdotool key --clearmodifiers ctrl+v
sleep 0.25
EOF
chmod +x "$paste_drv"
set +e
drive_gui "$paste_home" "$paste_log" "$paste_drv" \
  "LUNDUKE_CALC_FACE=prog-rpn LUNDUKE_CALC_WORD=8"
paste_status=$?
set -e
paste_out=$(cat "$paste_log")
rm -f "$paste_log" "$paste_drv"
if [ "$paste_status" -ne 0 ]; then
  rm -rf "$paste_home"
  fail "paste overflow GUI run failed" "$paste_out"
fi
perr=$(last_field "$paste_out" "session_prpn_error=")
px=$(last_field "$paste_out" "session_prpn_x=")
if [ "$perr" != "session_prpn_error=Too big for 8-bit unsigned" ]; then
  rm -rf "$paste_home"
  fail "paste 999 did not report the overflow" "$paste_out"
fi
if [ "$px" != "session_prpn_x=0" ]; then
  rm -rf "$paste_home"
  fail "paste 999 changed X" "$paste_out"
fi
rm -rf "$paste_home"

sign_home=$(mktemp -d)
sign_log=$(mktemp)
sign_drv=$(mktemp)
mkdir -p "$sign_home/.config/lunduke-calculator"
cat > "$sign_home/.config/lunduke-calculator/settings.ini" <<'EOF'
[general]
faceplate=4
word_bits=64
word_signed=1
prog_base=10
width=900
height=640
show_tape=false
EOF
cat > "$sign_drv" <<'EOF'
#!/bin/sh
printf '+42' | xclip -selection clipboard
timeout 4 xdotool key --clearmodifiers ctrl+v
sleep 0.2
printf -- '-0xFF' | xclip -selection clipboard
timeout 4 xdotool key --clearmodifiers ctrl+v
sleep 0.25
EOF
chmod +x "$sign_drv"
set +e
drive_gui "$sign_home" "$sign_log" "$sign_drv" "LUNDUKE_CALC_FACE=prog-rpn"
sign_status=$?
set -e
sign_out=$(cat "$sign_log")
rm -f "$sign_log" "$sign_drv"
if [ "$sign_status" -ne 0 ]; then
  rm -rf "$sign_home"
  fail "signed paste GUI run failed" "$sign_out"
fi
sx=$(last_field "$sign_out" "session_prpn_x=")
sy=$(last_field "$sign_out" "session_prpn_y=")
if [ "$sx" != "session_prpn_x=-255" ]; then
  rm -rf "$sign_home"
  fail "paste -0xFF did not land in X" "$sign_out"
fi
if [ "$sy" != "session_prpn_y=42" ]; then
  rm -rf "$sign_home"
  fail "paste +42 did not stay on the stack" "$sign_out"
fi
rm -rf "$sign_home"

# Bug 3: Ctrl+T on a 1600 px screen keeps the tape visible.
tape_case() {
  face=$1
  label=$2
  home=$(mktemp -d)
  log=$(mktemp)
  drv=$(mktemp)
  mkdir -p "$home/.config/lunduke-calculator"
  cat > "$home/.config/lunduke-calculator/settings.ini" <<EOF
[general]
faceplate=$face
width=1580
height=700
show_tape=false
word_bits=64
EOF
  cat > "$drv" <<'EOF'
#!/bin/sh
timeout 4 xdotool key --clearmodifiers ctrl+t
sleep 2.0
EOF
  chmod +x "$drv"
  set +e
  drive_gui "$home" "$log" "$drv" "LUNDUKE_CALC_GEOMETRY=1580x700"
  status=$?
  set -e
  out=$(cat "$log")
  rm -f "$log" "$drv"
  if [ "$status" -ne 0 ]; then
    rm -rf "$home"
    fail "$label Ctrl+T run failed" "$out"
  fi
  check_tape "$label" "$out"
  rm -rf "$home"
}

tape_case 0 "Basic"
tape_case 4 "Programmer RPN"

restore_home=$(mktemp -d)
restore_log=$(mktemp)
restore_drv=$(mktemp)
mkdir -p "$restore_home/.config/lunduke-calculator"
cat > "$restore_home/.config/lunduke-calculator/settings.ini" <<'EOF'
[general]
faceplate=0
width=2000
height=700
show_tape=true
paned_basic=320
EOF
cat > "$restore_drv" <<'EOF'
#!/bin/sh
sleep 1.5
EOF
chmod +x "$restore_drv"
set +e
drive_gui "$restore_home" "$restore_log" "$restore_drv" ""
restore_status=$?
set -e
restore_out=$(cat "$restore_log")
rm -f "$restore_log" "$restore_drv"
if [ "$restore_status" -ne 0 ]; then
  rm -rf "$restore_home"
  fail "tape restore run failed" "$restore_out"
fi
check_tape "restore" "$restore_out"
rm -rf "$restore_home"

echo "round8 ok"

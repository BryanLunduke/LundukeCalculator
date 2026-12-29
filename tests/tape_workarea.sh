#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# Paper Tape must stay inside the monitor work area in a wide, non-maximized
# window. Matchbox is not used: it maximizes the window and hides this bug.
set -eu
bin=${1:-}
if [ -z "$bin" ] || [ ! -x "$bin" ]; then
  echo "tape_workarea: missing calculator binary" >&2
  exit 1
fi

fail() {
  echo "tape_workarea: $1" >&2
  shift
  if [ "$#" -gt 0 ]; then
    printf '%s\n' "$@"
  fi
  exit 1
}

if ! command -v xdotool >/dev/null 2>&1; then
  fail "xdotool is required"
fi

last_field() {
  printf '%s\n' "$1" | grep -F "$2" | tail -1
}

field_num() {
  line=$(last_field "$1" "$2")
  printf '%s\n' "${line#*=}"
}

drive() {
  home=$1
  log=$2
  screen=$3
  geom=$4
  driver=$5
  mkdir -p "$home/.local/share/lunduke-calculator" "$home/.config/lunduke-calculator"
  HOME="$home" xvfb-run -a --server-args="-screen 0 ${screen}x24" \
    env LUNDUKE_CALC_SHOW=1 LUNDUKE_CALC_GEOMETRY="$geom" \
    timeout 40 sh -c '
      "$1" >"$2" 2>&1 &
      app=$!
      n=0
      while [ "$n" -lt 80 ]; do
        if timeout 1 xdotool search --name "Lunduke Calculator" >/dev/null 2>&1; then
          break
        fi
        n=$((n + 1))
        sleep 0.1
      done
      cid=$(timeout 4 xdotool search --name "Lunduke Calculator" | head -1)
      timeout 4 xdotool windowfocus "$cid" >/dev/null 2>&1 || true
      sleep 0.6
      "$3" "$cid"
      timeout 4 xdotool windowfocus "$cid" >/dev/null 2>&1 || true
      timeout 4 xdotool key --clearmodifiers ctrl+q >/dev/null 2>&1 || true
      sleep 0.5
      wait "$app" 2>/dev/null || true
    ' tape-workarea "$bin" "$log" "$driver"
}

check_on_screen() {
  label=$1
  out=$2
  mapped=$(last_field "$out" "session_tape_mapped=")
  if [ "$mapped" != "session_tape_mapped=1" ]; then
    fail "$label tape was not mapped" "$out"
  fi
  tape_w=$(field_num "$out" "session_tape_w=")
  if [ -z "$tape_w" ] || [ "$tape_w" -lt 240 ]; then
    fail "$label tape width is ${tape_w:-missing}" "$out"
  fi
  win_x=$(field_num "$out" "session_win_x=")
  win_w=$(field_num "$out" "session_win_w=")
  work_x=$(field_num "$out" "session_work_x=")
  work_w=$(field_num "$out" "session_work_w=")
  if [ -z "$win_w" ] || [ -z "$work_w" ]; then
    fail "$label missing window or work-area size" "$out"
  fi
  if [ "$win_w" -gt "$work_w" ]; then
    fail "$label window width $win_w exceeds work area $work_w" "$out"
  fi
  right=$((win_x + win_w))
  work_right=$((work_x + work_w))
  if [ "$win_x" -lt "$work_x" ] || [ "$right" -gt "$work_right" ]; then
    fail "$label window $win_x+$win_w is outside work area $work_x+$work_w" "$out"
  fi
}

open_tape() {
  cid=$1
  timeout 4 xdotool windowfocus "$cid" >/dev/null 2>&1 || true
  timeout 4 xdotool key --clearmodifiers ctrl+t
  sleep 1.2
}

# Wide Basic window on 1600x900: opening the tape must not grow past the screen.
home=$(mktemp -d)
log=$(mktemp)
drv=$(mktemp)
mkdir -p "$home/.config/lunduke-calculator"
cat > "$home/.config/lunduke-calculator/settings.ini" <<'EOF'
[general]
faceplate=0
width=1580
height=700
show_tape=false
EOF
cat > "$drv" <<'EOF'
#!/bin/sh
timeout 4 xdotool windowfocus "$1" >/dev/null 2>&1 || true
timeout 4 xdotool key --clearmodifiers ctrl+t
sleep 1.2
EOF
chmod +x "$drv"
mkdir -p "$home/.config/lunduke-calculator"
drive "$home" "$log" 1600x900 1580x700 "$drv" || fail "1580 Basic Ctrl+T run failed" "$(cat "$log")"
check_on_screen "1580 Basic" "$(cat "$log")"
rm -rf "$home" "$log" "$drv"

# 1400-wide window on the same screen.
home=$(mktemp -d)
log=$(mktemp)
drv=$(mktemp)
mkdir -p "$home/.config/lunduke-calculator"
cat > "$home/.config/lunduke-calculator/settings.ini" <<'EOF'
[general]
faceplate=0
width=1400
height=700
show_tape=false
EOF
cat > "$drv" <<'EOF'
#!/bin/sh
timeout 4 xdotool windowfocus "$1" >/dev/null 2>&1 || true
timeout 4 xdotool key --clearmodifiers ctrl+t
sleep 1.2
EOF
chmod +x "$drv"
drive "$home" "$log" 1600x900 1400x700 "$drv" || fail "1400 Basic Ctrl+T run failed" "$(cat "$log")"
check_on_screen "1400 Basic" "$(cat "$log")"
rm -rf "$home" "$log" "$drv"

# 1100-wide window on 1280x800.
home=$(mktemp -d)
log=$(mktemp)
drv=$(mktemp)
mkdir -p "$home/.config/lunduke-calculator"
cat > "$home/.config/lunduke-calculator/settings.ini" <<'EOF'
[general]
faceplate=0
width=1100
height=700
show_tape=false
EOF
cat > "$drv" <<'EOF'
#!/bin/sh
timeout 4 xdotool windowfocus "$1" >/dev/null 2>&1 || true
timeout 4 xdotool key --clearmodifiers ctrl+t
sleep 1.2
EOF
chmod +x "$drv"
drive "$home" "$log" 1280x800 1100x700 "$drv" || fail "1100 Basic Ctrl+T run failed" "$(cat "$log")"
check_on_screen "1100 Basic" "$(cat "$log")"
rm -rf "$home" "$log" "$drv"

# Default-size window still opens the tape on screen.
home=$(mktemp -d)
log=$(mktemp)
drv=$(mktemp)
mkdir -p "$home/.config/lunduke-calculator"
cat > "$drv" <<'EOF'
#!/bin/sh
timeout 4 xdotool windowfocus "$1" >/dev/null 2>&1 || true
timeout 4 xdotool key --clearmodifiers ctrl+t
sleep 1.2
EOF
chmod +x "$drv"
drive "$home" "$log" 1600x900 480x600 "$drv" || fail "default Ctrl+T run failed" "$(cat "$log")"
check_on_screen "default" "$(cat "$log")"
def_w=$(field_num "$(cat "$log")" "session_win_w=")
if [ -z "$def_w" ] || [ "$def_w" -lt 700 ]; then
  fail "default window did not grow for the tape, width ${def_w:-missing}" "$(cat "$log")"
fi
rm -rf "$home" "$log" "$drv"

# A window already as wide as the screen keeps the tape visible.
home=$(mktemp -d)
log=$(mktemp)
drv=$(mktemp)
mkdir -p "$home/.config/lunduke-calculator"
cat > "$home/.config/lunduke-calculator/settings.ini" <<'EOF'
[general]
faceplate=0
width=1600
height=700
show_tape=false
EOF
cat > "$drv" <<'EOF'
#!/bin/sh
timeout 4 xdotool windowfocus "$1" >/dev/null 2>&1 || true
timeout 4 xdotool key --clearmodifiers ctrl+t
sleep 1.2
EOF
chmod +x "$drv"
drive "$home" "$log" 1600x900 1600x700 "$drv" || fail "full-width Ctrl+T run failed" "$(cat "$log")"
check_on_screen "full-width" "$(cat "$log")"
rm -rf "$home" "$log" "$drv"

# Right-edge default window: tape stays on screen after opening.
home=$(mktemp -d)
log=$(mktemp)
drv=$(mktemp)
mkdir -p "$home/.config/lunduke-calculator"
cat > "$drv" <<'EOF'
#!/bin/sh
timeout 4 xdotool windowmove "$1" 1120 0
sleep 0.3
timeout 4 xdotool windowfocus "$1" >/dev/null 2>&1 || true
timeout 4 xdotool key --clearmodifiers ctrl+t
sleep 1.2
EOF
chmod +x "$drv"
drive "$home" "$log" 1600x900 480x600 "$drv" || fail "right-edge Ctrl+T run failed" "$(cat "$log")"
check_on_screen "right-edge" "$(cat "$log")"
rm -rf "$home" "$log" "$drv"

# Restoring a saved window wider than the screen with the tape already open.
home=$(mktemp -d)
log=$(mktemp)
drv=$(mktemp)
mkdir -p "$home/.config/lunduke-calculator"
cat > "$home/.config/lunduke-calculator/settings.ini" <<'EOF'
[general]
faceplate=0
width=2000
height=700
show_tape=true
paned_basic=320
EOF
cat > "$drv" <<'EOF'
#!/bin/sh
sleep 1.0
EOF
chmod +x "$drv"
drive "$home" "$log" 1600x900 2000x700 "$drv" || fail "restore run failed" "$(cat "$log")"
check_on_screen "restore" "$(cat "$log")"
rm -rf "$home" "$log" "$drv"

# Opening and closing the tape must not shrink or grow the window cumulatively.
home=$(mktemp -d)
log=$(mktemp)
drv=$(mktemp)
widths=$(mktemp)
mkdir -p "$home/.config/lunduke-calculator"
cat > "$home/.config/lunduke-calculator/settings.ini" <<'EOF'
[general]
faceplate=0
width=1580
height=700
show_tape=false
EOF
cat > "$drv" <<EOF
#!/bin/sh
cid=\$1
timeout 4 xdotool windowfocus "\$cid" >/dev/null 2>&1 || true
eval \$(xdotool getwindowgeometry --shell "\$cid")
echo "start=\$WIDTH" > "$widths"
timeout 4 xdotool key --clearmodifiers ctrl+t
sleep 1.2
timeout 4 xdotool key --clearmodifiers ctrl+t
sleep 1.2
eval \$(xdotool getwindowgeometry --shell "\$cid")
echo "close1=\$WIDTH" >> "$widths"
timeout 4 xdotool key --clearmodifiers ctrl+t
sleep 1.2
timeout 4 xdotool key --clearmodifiers ctrl+t
sleep 1.2
eval \$(xdotool getwindowgeometry --shell "\$cid")
echo "close2=\$WIDTH" >> "$widths"
EOF
chmod +x "$drv"
drive "$home" "$log" 1600x900 1580x700 "$drv" || fail "toggle run failed" "$(cat "$log")"
start_w=$(grep '^start=' "$widths" | cut -d= -f2)
close1=$(grep '^close1=' "$widths" | cut -d= -f2)
close2=$(grep '^close2=' "$widths" | cut -d= -f2)
if [ "$start_w" != "1580" ]; then
  fail "toggle start width is ${start_w:-missing}, expected 1580" "$(cat "$widths")" "$(cat "$log")"
fi
if [ "$close1" != "$start_w" ] || [ "$close2" != "$start_w" ]; then
  fail "toggling the tape changed the closed width: start=$start_w close1=$close1 close2=$close2" \
    "$(cat "$widths")" "$(cat "$log")"
fi
rm -rf "$home" "$log" "$drv" "$widths"

echo "tape_workarea ok"

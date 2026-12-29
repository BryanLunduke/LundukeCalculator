#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# Paper Tape width under xfwm4. The no-WM tape-workarea test never sees
# default animations finishing after the last resize, or the decorated frame.
set -eu
bin=${1:-}
if [ -z "$bin" ] || [ ! -x "$bin" ]; then
  echo "tape_xfwm4: missing calculator binary" >&2
  exit 1
fi

fail() {
  echo "tape_xfwm4: $1" >&2
  shift
  if [ "$#" -gt 0 ]; then
    printf '%s\n' "$@"
  fi
  exit 1
}

if ! command -v xdotool >/dev/null 2>&1; then
  fail "xdotool is required"
fi
if ! command -v xfwm4 >/dev/null 2>&1; then
  fail "xfwm4 is required"
fi
if ! command -v xwininfo >/dev/null 2>&1 || ! command -v xprop >/dev/null 2>&1; then
  fail "xwininfo and xprop are required"
fi
if ! command -v dbus-run-session >/dev/null 2>&1; then
  fail "dbus-run-session is required"
fi

work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT

# Drive one Xvfb + xfwm4 session. The driver talks to the calculator window.
drive() {
  home=$1
  log=$2
  screen=$3
  geom=$4
  driver=$5
  mkdir -p "$home/.local/share/lunduke-calculator" "$home/.config/lunduke-calculator"
  HOME="$home" xvfb-run -a --server-args="-screen 0 ${screen}x24" \
    dbus-run-session -- env LUNDUKE_CALC_SHOW=1 LUNDUKE_CALC_GEOMETRY="$geom" \
    timeout 90 sh -c '
      bin=$1
      log=$2
      driver=$3
      xfwm4 --compositor=off >"$log.wm" 2>&1 &
      wm=$!
      n=0
      while [ "$n" -lt 40 ]; do
        if xprop -root _NET_SUPPORTING_WM_CHECK >/dev/null 2>&1; then
          break
        fi
        n=$((n + 1))
        sleep 0.1
      done
      "$bin" >"$log" 2>&1 &
      app=$!
      n=0
      cid=""
      while [ "$n" -lt 80 ]; do
        cid=$(timeout 1 xdotool search --name "Lunduke Calculator" 2>/dev/null | head -1 || true)
        if [ -n "$cid" ]; then
          break
        fi
        n=$((n + 1))
        sleep 0.1
      done
      if [ -z "$cid" ]; then
        echo "tape_xfwm4: calculator window did not appear" >&2
        kill "$wm" "$app" 2>/dev/null || true
        exit 1
      fi
      timeout 4 xdotool windowfocus "$cid" >/dev/null 2>&1 || true
      sleep 0.9
      "$driver" "$cid"
      timeout 4 xdotool windowfocus "$cid" >/dev/null 2>&1 || true
      timeout 4 xdotool key --clearmodifiers ctrl+q >/dev/null 2>&1 || true
      sleep 0.4
      wait "$app" 2>/dev/null || true
      kill "$wm" 2>/dev/null || true
      wait "$wm" 2>/dev/null || true
    ' tape-xfwm4 "$bin" "$log" "$driver"
}

client_width() {
  timeout 4 xdotool getwindowgeometry --shell "$1" | awk -F= '/^WIDTH=/{print $2}'
}

frame_box() {
  cid=$1
  parent=$(xwininfo -id "$cid" -tree | awk '/Parent window id/{print $4; exit}')
  if [ -z "$parent" ] || [ "$parent" = "0x0" ]; then
    parent=$cid
  fi
  xwininfo -id "$parent" | awk '
    /Absolute upper-left X/{x=$NF}
    /Absolute upper-left Y/{y=$NF}
    /Width:/{w=$NF}
    /Height:/{h=$NF}
    END { print x, y, w, h }
  '
}

# Send Ctrl+T and wait until the width actually changes, then let the
# animation finish. A missed key would otherwise shift every later sample.
cat > "$work/toggle.sh" <<'EOF'
#!/bin/sh
cid=$1
timeout 4 xdotool windowfocus "$cid" >/dev/null 2>&1 || true
eval $(xdotool getwindowgeometry --shell "$cid")
before=$WIDTH
timeout 4 xdotool key --clearmodifiers ctrl+t
n=0
changed=0
while [ "$n" -lt 15 ]; do
  sleep 0.1
  eval $(xdotool getwindowgeometry --shell "$cid")
  if [ "$WIDTH" != "$before" ]; then
    changed=1
    break
  fi
  n=$((n + 1))
done
if [ "$changed" -eq 0 ]; then
  timeout 4 xdotool windowfocus "$cid" >/dev/null 2>&1 || true
  timeout 4 xdotool key --clearmodifiers ctrl+t
fi
sleep 0.6
prev=""
stable=0
n=0
while [ "$n" -lt 16 ]; do
  sleep 0.15
  eval $(xdotool getwindowgeometry --shell "$cid")
  if [ -n "$prev" ] && [ "$WIDTH" = "$prev" ]; then
    stable=$((stable + 1))
    if [ "$stable" -ge 2 ]; then
      exit 0
    fi
  else
    stable=0
  fi
  prev=$WIDTH
  n=$((n + 1))
done
EOF
chmod +x "$work/toggle.sh"

write_settings() {
  home=$1
  width=$2
  paned=$3
  face=${4:-0}
  tape=${5:-false}
  mkdir -p "$home/.config/lunduke-calculator"
  cat > "$home/.config/lunduke-calculator/settings.ini" <<EOF
[general]
faceplate=$face
width=$width
height=600
show_tape=$tape
paned_basic=$paned
paned_sci=$paned
paned_prog=$paned
paned_rpn=$paned
paned_prog_rpn=$paned
EOF
}

saved_paned() {
  home=$1
  key=$2
  awk -F= -v k="$key" '$1==k {print $2}' "$home/.config/lunduke-calculator/settings.ini"
}

# --- Width drift: default 480 Basic window, eight Ctrl+T cycles. ---
home="$work/drift"
log="$work/drift.log"
drv="$work/drift.drv"
widths="$work/drift.widths"
write_settings "$home" 480 320 0 false
cat > "$drv" <<EOF
#!/bin/sh
cid=\$1
timeout 4 xdotool windowfocus "\$cid" >/dev/null 2>&1 || true
eval \$(xdotool getwindowgeometry --shell "\$cid")
echo "start=\$WIDTH" > "$widths"
i=1
while [ "\$i" -le 8 ]; do
  "$work/toggle.sh" "\$cid"
  eval \$(xdotool getwindowgeometry --shell "\$cid")
  echo "open\$i=\$WIDTH" >> "$widths"
  "$work/toggle.sh" "\$cid"
  eval \$(xdotool getwindowgeometry --shell "\$cid")
  echo "closed\$i=\$WIDTH" >> "$widths"
  i=\$((i + 1))
done
EOF
chmod +x "$drv"
drive "$home" "$log" 1600x900 480x600 "$drv" || fail "default cycle run failed" "$(cat "$log")"
start_w=$(awk -F= '/^start=/{print $2}' "$widths")
if [ "$start_w" != "480" ]; then
  fail "default start width is ${start_w:-missing}" "$(cat "$widths")" "$(cat "$log")"
fi
open1=$(awk -F= '/^open1=/{print $2}' "$widths")
if [ -z "$open1" ] || [ "$open1" -lt 700 ]; then
  fail "default tape did not open, width ${open1:-missing}" "$(cat "$widths")"
fi
i=1
while [ "$i" -le 8 ]; do
  open=$(awk -F= -v k="open$i" '$1==k {print $2}' "$widths")
  closed=$(awk -F= -v k="closed$i" '$1==k {print $2}' "$widths")
  if [ "$open" != "$open1" ]; then
    fail "open width drifted: open1=$open1 open$i=$open" "$(cat "$widths")" "$(cat "$log")"
  fi
  if [ "$closed" != "480" ]; then
    fail "closed width drifted: closed$i=$closed" "$(cat "$widths")" "$(cat "$log")"
  fi
  i=$((i + 1))
done
paned=$(saved_paned "$home" paned_basic)
if [ "$paned" != "320" ]; then
  fail "saved paned_basic drifted to ${paned:-missing}" "$(cat "$home/.config/lunduke-calculator/settings.ini")"
fi

# Relaunch must keep the same open and closed widths.
log="$work/relaunch.log"
drv="$work/relaunch.drv"
widths="$work/relaunch.widths"
cat > "$drv" <<EOF
#!/bin/sh
cid=\$1
timeout 4 xdotool windowfocus "\$cid" >/dev/null 2>&1 || true
eval \$(xdotool getwindowgeometry --shell "\$cid")
echo "start=\$WIDTH" > "$widths"
"$work/toggle.sh" "\$cid"
eval \$(xdotool getwindowgeometry --shell "\$cid")
echo "open=\$WIDTH" >> "$widths"
"$work/toggle.sh" "\$cid"
eval \$(xdotool getwindowgeometry --shell "\$cid")
echo "closed=\$WIDTH" >> "$widths"
EOF
chmod +x "$drv"
drive "$home" "$log" 1600x900 480x600 "$drv" || fail "relaunch run failed" "$(cat "$log")"
re_start=$(awk -F= '/^start=/{print $2}' "$widths")
re_open=$(awk -F= '/^open=/{print $2}' "$widths")
re_closed=$(awk -F= '/^closed=/{print $2}' "$widths")
if [ "$re_start" != "480" ] || [ "$re_closed" != "480" ]; then
  fail "relaunch closed width changed: start=$re_start closed=$re_closed" "$(cat "$widths")"
fi
if [ "$re_open" != "$open1" ]; then
  fail "relaunch open width $re_open differs from $open1" "$(cat "$widths")" "$(cat "$log")"
fi

# A 900-wide window must also keep a stable open width.
home="$work/w900"
log="$work/w900.log"
drv="$work/w900.drv"
widths="$work/w900.widths"
write_settings "$home" 900 320 0 false
cat > "$drv" <<EOF
#!/bin/sh
cid=\$1
timeout 4 xdotool windowfocus "\$cid" >/dev/null 2>&1 || true
i=1
open1=""
while [ "\$i" -le 6 ]; do
  "$work/toggle.sh" "\$cid"
  eval \$(xdotool getwindowgeometry --shell "\$cid")
  echo "open\$i=\$WIDTH" >> "$widths"
  if [ "\$i" -eq 1 ]; then open1=\$WIDTH; fi
  "$work/toggle.sh" "\$cid"
  eval \$(xdotool getwindowgeometry --shell "\$cid")
  echo "closed\$i=\$WIDTH" >> "$widths"
  i=\$((i + 1))
done
EOF
chmod +x "$drv"
: > "$widths"
drive "$home" "$log" 1600x900 900x600 "$drv" || fail "900-wide cycle run failed" "$(cat "$log")"
open1=$(awk -F= '/^open1=/{print $2}' "$widths")
i=1
while [ "$i" -le 6 ]; do
  open=$(awk -F= -v k="open$i" '$1==k {print $2}' "$widths")
  closed=$(awk -F= -v k="closed$i" '$1==k {print $2}' "$widths")
  if [ "$open" != "$open1" ]; then
    fail "900-wide open width drifted: open1=$open1 open$i=$open" "$(cat "$widths")"
  fi
  if [ "$closed" != "900" ]; then
    fail "900-wide closed width drifted: closed$i=$closed" "$(cat "$widths")"
  fi
  i=$((i + 1))
done

# Rapid toggling mid-animation must still settle on the same open/closed pair.
home="$work/rapid"
log="$work/rapid.log"
drv="$work/rapid.drv"
widths="$work/rapid.widths"
write_settings "$home" 480 320 0 false
cat > "$drv" <<EOF
#!/bin/sh
cid=\$1
timeout 4 xdotool windowfocus "\$cid" >/dev/null 2>&1 || true
i=1
while [ "\$i" -le 7 ]; do
  timeout 4 xdotool key --clearmodifiers ctrl+t
  sleep 0.05
  i=\$((i + 1))
done
sleep 0.7
eval \$(xdotool getwindowgeometry --shell "\$cid")
echo "after_rapid=\$WIDTH" > "$widths"
timeout 4 xdotool key --clearmodifiers ctrl+t
sleep 0.8
eval \$(xdotool getwindowgeometry --shell "\$cid")
echo "after_close=\$WIDTH" >> "$widths"
timeout 4 xdotool key --clearmodifiers ctrl+t
sleep 0.8
eval \$(xdotool getwindowgeometry --shell "\$cid")
echo "reopen=\$WIDTH" >> "$widths"
EOF
chmod +x "$drv"
drive "$home" "$log" 1600x900 480x600 "$drv" || fail "rapid toggle run failed" "$(cat "$log")"
after_rapid=$(awk -F= '/^after_rapid=/{print $2}' "$widths")
after_close=$(awk -F= '/^after_close=/{print $2}' "$widths")
reopen=$(awk -F= '/^reopen=/{print $2}' "$widths")
# Seven toggles from a closed start ends with the tape open.
if [ "$after_close" != "480" ]; then
  fail "rapid toggling left closed width $after_close" "$(cat "$widths")" "$(cat "$log")"
fi
if [ -z "$reopen" ] || [ "$reopen" -lt 700 ]; then
  fail "rapid toggling did not reopen the tape, width ${reopen:-missing}" "$(cat "$widths")"
fi
# Re-open after the rapid burst must match the first settled default open width.
home_ref="$work/drift"
ref_open=$(awk -F= '/^open1=/{print $2}' "$work/drift.widths")
if [ "$reopen" != "$ref_open" ]; then
  fail "rapid toggling changed the open width: reopen=$reopen expected $ref_open" \
    "$(cat "$widths")" "$(cat "$log")"
fi
if [ "$after_rapid" != "$ref_open" ]; then
  fail "rapid toggling settled at $after_rapid, expected open width $ref_open" \
    "$(cat "$widths")" "$(cat "$log")"
fi

# Every mode keeps a stable open and closed width.
for mode in 1 2 3 4 5; do
  home="$work/mode$mode"
  log="$work/mode$mode.log"
  drv="$work/mode$mode.drv"
  widths="$work/mode$mode.widths"
  write_settings "$home" 480 320 0 false
  cat > "$drv" <<EOF
#!/bin/sh
cid=\$1
timeout 4 xdotool windowfocus "\$cid" >/dev/null 2>&1 || true
timeout 4 xdotool key --clearmodifiers ctrl+$mode
sleep 0.35
eval \$(xdotool getwindowgeometry --shell "\$cid")
echo "start=\$WIDTH" > "$widths"
i=1
while [ "\$i" -le 4 ]; do
  "$work/toggle.sh" "\$cid"
  eval \$(xdotool getwindowgeometry --shell "\$cid")
  echo "open\$i=\$WIDTH" >> "$widths"
  "$work/toggle.sh" "\$cid"
  eval \$(xdotool getwindowgeometry --shell "\$cid")
  echo "closed\$i=\$WIDTH" >> "$widths"
  i=\$((i + 1))
done
EOF
  chmod +x "$drv"
  drive "$home" "$log" 1600x900 480x600 "$drv" || fail "mode $mode cycle run failed" "$(cat "$log")"
  start_w=$(awk -F= '/^start=/{print $2}' "$widths")
  open1=$(awk -F= '/^open1=/{print $2}' "$widths")
  if [ -z "$start_w" ] || [ -z "$open1" ] || [ "$open1" -le "$start_w" ]; then
    fail "mode $mode tape did not open: start=$start_w open=$open1" "$(cat "$widths")" "$(cat "$log")"
  fi
  i=1
  while [ "$i" -le 4 ]; do
    open=$(awk -F= -v k="open$i" '$1==k {print $2}' "$widths")
    closed=$(awk -F= -v k="closed$i" '$1==k {print $2}' "$widths")
    if [ "$open" != "$open1" ]; then
      fail "mode $mode open width drifted: open1=$open1 open$i=$open" "$(cat "$widths")"
    fi
    if [ "$closed" != "$start_w" ]; then
      fail "mode $mode closed width drifted: start=$start_w closed$i=$closed" "$(cat "$widths")"
    fi
    i=$((i + 1))
  done
done

# A tape width the user already saved must be kept, not reset to 320.
home="$work/saved"
log="$work/saved.log"
drv="$work/saved.drv"
widths="$work/saved.widths"
write_settings "$home" 480 400 0 false
cat > "$drv" <<EOF
#!/bin/sh
cid=\$1
"$work/toggle.sh" "\$cid"
eval \$(xdotool getwindowgeometry --shell "\$cid")
echo "open=\$WIDTH" > "$widths"
"$work/toggle.sh" "\$cid"
"$work/toggle.sh" "\$cid"
eval \$(xdotool getwindowgeometry --shell "\$cid")
echo "reopen=\$WIDTH" >> "$widths"
EOF
chmod +x "$drv"
drive "$home" "$log" 1600x900 480x600 "$drv" || fail "saved paned run failed" "$(cat "$log")"
open_w=$(awk -F= '/^open=/{print $2}' "$widths")
reopen_w=$(awk -F= '/^reopen=/{print $2}' "$widths")
if [ "$open_w" != "880" ]; then
  fail "saved 400 px tape opened at ${open_w:-missing}, expected 880" "$(cat "$widths")" "$(cat "$log")"
fi
if [ "$reopen_w" != "880" ]; then
  fail "saved 400 px tape reopened at ${reopen_w:-missing}, expected 880" "$(cat "$widths")"
fi
paned=$(saved_paned "$home" paned_basic)
if [ "$paned" != "400" ]; then
  fail "saved paned_basic was rewritten to ${paned:-missing}" \
    "$(cat "$home/.config/lunduke-calculator/settings.ini")"
fi

# Frame overhang: a wide window clamped to the work area must keep the
# decorated frame inside the screen, then restore the earlier width.
home="$work/wide"
log="$work/wide.log"
drv="$work/wide.drv"
geomf="$work/wide.geom"
write_settings "$home" 1400 320 0 false
cat > "$drv" <<EOF
#!/bin/sh
cid=\$1
timeout 4 xdotool windowfocus "\$cid" >/dev/null 2>&1 || true
eval \$(xdotool getwindowgeometry --shell "\$cid")
echo "closed=\$WIDTH" > "$geomf"
"$work/toggle.sh" "\$cid"
eval \$(xdotool getwindowgeometry --shell "\$cid")
echo "open_client=\$WIDTH" >> "$geomf"
parent=\$(xwininfo -id "\$cid" -tree | awk '/Parent window id/{print \$4; exit}')
if [ -z "\$parent" ] || [ "\$parent" = "0x0" ]; then
  parent=\$cid
fi
xwininfo -id "\$parent" | awk '
  /Absolute upper-left X/{x=\$NF}
  /Width:/{w=\$NF}
  END { print "frame_x=" x; print "frame_w=" w; print "frame_right=" x+w }
' >> "$geomf"
"$work/toggle.sh" "\$cid"
eval \$(xdotool getwindowgeometry --shell "\$cid")
echo "restored=\$WIDTH" >> "$geomf"
EOF
chmod +x "$drv"
drive "$home" "$log" 1600x900 1400x700 "$drv" || fail "wide clamp run failed" "$(cat "$log")"
closed_w=$(awk -F= '/^closed=/{print $2}' "$geomf")
open_client=$(awk -F= '/^open_client=/{print $2}' "$geomf")
frame_x=$(awk -F= '/^frame_x=/{print $2}' "$geomf")
frame_right=$(awk -F= '/^frame_right=/{print $2}' "$geomf")
restored=$(awk -F= '/^restored=/{print $2}' "$geomf")
if [ "$closed_w" != "1400" ]; then
  fail "wide start width is ${closed_w:-missing}" "$(cat "$geomf")" "$(cat "$log")"
fi
if [ -z "$open_client" ] || [ "$open_client" -lt 1400 ]; then
  fail "wide window did not keep the tape on screen, client ${open_client:-missing}" "$(cat "$geomf")"
fi
if [ -z "$frame_x" ] || [ "$frame_x" -lt 0 ]; then
  fail "wide open frame left edge ${frame_x:-missing} is off screen" "$(cat "$geomf")"
fi
if [ -z "$frame_right" ] || [ "$frame_right" -gt 1600 ]; then
  fail "wide open frame right edge ${frame_right:-missing} extends past 1600" "$(cat "$geomf")" "$(cat "$log")"
fi
if [ "$restored" != "1400" ]; then
  fail "closing the wide tape restored ${restored:-missing}, expected 1400" "$(cat "$geomf")"
fi
work_w=$(grep -F "session_work_w=" "$log" | tail -1)
if [ "$work_w" != "session_work_w=1600" ]; then
  fail "wide run missing 1600 work area" "$(cat "$log")"
fi

# Restored oversized window with the tape already open: frame stays on screen.
home="$work/restore"
log="$work/restore.log"
drv="$work/restore.drv"
geomf="$work/restore.geom"
write_settings "$home" 2000 320 0 true
cat > "$drv" <<EOF
#!/bin/sh
cid=\$1
sleep 1.8
eval \$(xdotool getwindowgeometry --shell "\$cid")
echo "client=\$WIDTH" > "$geomf"
parent=\$(xwininfo -id "\$cid" -tree | awk '/Parent window id/{print \$4; exit}')
if [ -z "\$parent" ] || [ "\$parent" = "0x0" ]; then
  parent=\$cid
fi
xwininfo -id "\$parent" | awk '
  /Absolute upper-left X/{x=\$NF}
  /Width:/{w=\$NF}
  END { print "frame_x=" x; print "frame_w=" w; print "frame_right=" x+w }
' >> "$geomf"
EOF
chmod +x "$drv"
drive "$home" "$log" 1600x900 2000x700 "$drv" || fail "restore clamp run failed" "$(cat "$log")"
frame_x=$(awk -F= '/^frame_x=/{print $2}' "$geomf")
frame_right=$(awk -F= '/^frame_right=/{print $2}' "$geomf")
if [ -z "$frame_x" ] || [ "$frame_x" -lt 0 ]; then
  fail "restored frame left edge ${frame_x:-missing} is off screen" "$(cat "$geomf")"
fi
if [ -z "$frame_right" ] || [ "$frame_right" -gt 1600 ]; then
  fail "restored frame right edge ${frame_right:-missing} extends past 1600" "$(cat "$geomf")" "$(cat "$log")"
fi
mapped=$(grep -F "session_tape_mapped=" "$log" | tail -1)
if [ "$mapped" != "session_tape_mapped=1" ]; then
  fail "restored window did not keep the tape mapped" "$(cat "$log")"
fi
tape_w=$(grep -F "session_tape_w=" "$log" | tail -1)
tape_w=${tape_w#session_tape_w=}
if [ -z "$tape_w" ] || [ "$tape_w" -lt 240 ]; then
  fail "restored tape width is ${tape_w:-missing}" "$(cat "$log")"
fi

# A user move partly off the screen must stay where the user put it.
home="$work/offscreen"
log="$work/offscreen.log"
drv="$work/offscreen.drv"
geomf="$work/offscreen.geom"
write_settings "$home" 480 320 0 false
cat > "$drv" <<EOF
#!/bin/sh
cid=\$1
timeout 4 xdotool windowfocus "\$cid" >/dev/null 2>&1 || true
# Wait out the launch frame clamp, then move the window.
sleep 2.2
xdotool windowmove "\$cid" 1400 80
sleep 0.45
parent=\$(xwininfo -id "\$cid" -tree | awk '/Parent window id/{print \$4; exit}')
if [ -z "\$parent" ] || [ "\$parent" = "0x0" ]; then
  parent=\$cid
fi
xwininfo -id "\$parent" | awk '
  /Absolute upper-left X/{x=\$NF}
  /Width:/{w=\$NF}
  END { print "right_x=" x; print "right_w=" w; print "right_edge=" x+w }
' > "$geomf"
xdotool windowmove "\$cid" -80 80
sleep 0.45
parent=\$(xwininfo -id "\$cid" -tree | awk '/Parent window id/{print \$4; exit}')
if [ -z "\$parent" ] || [ "\$parent" = "0x0" ]; then
  parent=\$cid
fi
xwininfo -id "\$parent" | awk '
  /Absolute upper-left X/{x=\$NF}
  END { print "left_x=" x }
' >> "$geomf"
EOF
chmod +x "$drv"
drive "$home" "$log" 1600x900 480x600 "$drv" || fail "off-screen move run failed" "$(cat "$log")"
right_x=$(awk -F= '/^right_x=/{print $2}' "$geomf")
right_edge=$(awk -F= '/^right_edge=/{print $2}' "$geomf")
left_x=$(awk -F= '/^left_x=/{print $2}' "$geomf")
if [ -z "$right_x" ] || [ "$right_x" -lt 1300 ]; then
  fail "user move to the right edge was pulled back, frame x=${right_x:-missing}" "$(cat "$geomf")" "$(cat "$log")"
fi
if [ -z "$right_edge" ] || [ "$right_edge" -le 1600 ]; then
  fail "user move did not leave the frame partly off screen, right edge=${right_edge:-missing}" "$(cat "$geomf")"
fi
if [ -z "$left_x" ] || [ "$left_x" -ge 0 ]; then
  fail "user move past the left edge was pulled back, frame x=${left_x:-missing}" "$(cat "$geomf")" "$(cat "$log")"
fi

# A press on a keypad child must not leave the divider-drag flag stuck on.
# After that press, a user resize must keep the saved tape width.
home="$work/childpress"
log="$work/childpress.log"
drv="$work/childpress.drv"
write_settings "$home" 480 320 0 false
cat > "$drv" <<'EOF'
#!/bin/sh
cid=$1
timeout 4 xdotool windowfocus "$cid" >/dev/null 2>&1 || true
timeout 4 xdotool key --clearmodifiers ctrl+t
sleep 0.7
eval $(xdotool getwindowgeometry --shell "$cid")
# Click a Basic key on the face, then release over the tape.
xdotool mousemove $((X + 80)) $((Y + 360))
xdotool click 1
sleep 0.2
xdotool mousemove $((X + 620)) $((Y + 200))
xdotool mousedown 1
xdotool mouseup 1
sleep 0.2
xdotool windowsize "$cid" 900 600
sleep 0.5
EOF
chmod +x "$drv"
drive "$home" "$log" 1600x900 480x600 "$drv" || fail "child press run failed" "$(cat "$log")"
paned=$(saved_paned "$home" paned_basic)
if [ "$paned" != "320" ]; then
  fail "press on a paned child rewrote paned_basic to ${paned:-missing}" \
    "$(cat "$home/.config/lunduke-calculator/settings.ini")" "$(cat "$log")"
fi

echo "tape_xfwm4 ok"

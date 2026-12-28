#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# Round 7 regressions: device nodes, save continuation, BOM tapes, paste spaces, NUL bytes.
set -eu
bin=${1:-}
if [ -z "$bin" ] || [ ! -x "$bin" ]; then
  echo "round7: missing calculator binary" >&2
  exit 1
fi

fail() {
  echo "round7: $1" >&2
  shift
  if [ "$#" -gt 0 ]; then
    printf '%s\n' "$@"
  fi
  exit 1
}

expect_cli_reject() {
  label=$1
  path=$2
  set +e
  out=$(timeout 3 "$bin" "$path" 2>&1)
  status=$?
  set -e
  if [ "$status" -eq 124 ]; then
    fail "$label hung" "$out"
  fi
  if [ "$status" -eq 0 ]; then
    fail "$label exited 0" "$out"
  fi
  printf '%s\n' "$out" | grep -F "lunduke-calculator:" >/dev/null || fail "$label printed no error" "$out"
}

# Bug 1: device nodes and FIFOs must fail quickly instead of hanging.
expect_cli_reject "/dev/zero" /dev/zero
expect_cli_reject "/dev/urandom" /dev/urandom
expect_cli_reject "/dev/null" /dev/null
fifo_dir=$(mktemp -d)
fifo="$fifo_dir/hang.tape"
mkfifo "$fifo"
expect_cli_reject "FIFO" "$fifo"
rm -rf "$fifo_dir"

# A symlink to a regular tape still opens.
sym_home=$(mktemp -d)
mkdir -p "$sym_home/.local/share/lunduke-calculator" "$sym_home/.config/lunduke-calculator"
real="$sym_home/real.tape"
link="$sym_home/link.tape"
printf '%s\n' '# lunduke-calculator tape 1' '2+2' > "$real"
ln -s real.tape "$link"
set +e
link_out=$(HOME="$sym_home" xvfb-run -a env LUNDUKE_CALC_SHOW=1 timeout 10 "$bin" --self-test "$link" 2>&1)
link_status=$?
set -e
if [ "$link_status" -ne 0 ]; then
  rm -rf "$sym_home"
  fail "symlink to a regular tape failed" "$link_out"
fi
printf '%s\n' "$link_out" | grep -F "session_first0=2+2" >/dev/null || {
  rm -rf "$sym_home"
  fail "symlink tape did not load the expression" "$link_out"
}
rm -rf "$sym_home"

# Session restore must not hang if a stored path is a device node.
dev_home=$(mktemp -d)
dev_data="$dev_home/.local/share/lunduke-calculator"
mkdir -p "$dev_data" "$dev_home/.config/lunduke-calculator"
printf '%s\n' '# lunduke-calculator tape 1' 'keep-session' > "$dev_data/tape.txt"
cat > "$dev_data/session.ini" <<'EOF'
[session]
count=2
active=0
title0=Tape
title1=Device
path0=
path1=/dev/zero
EOF
set +e
dev_out=$(HOME="$dev_home" xvfb-run -a env LUNDUKE_CALC_SHOW=1 timeout 8 "$bin" --self-test 2>&1)
dev_status=$?
set -e
if [ "$dev_status" -eq 124 ]; then
  rm -rf "$dev_home"
  fail "session path /dev/zero hung" "$dev_out"
fi
if [ "$dev_status" -ne 0 ]; then
  rm -rf "$dev_home"
  fail "session path /dev/zero exited $dev_status" "$dev_out"
fi
rm -rf "$dev_home"

# Bug 2: one unwritable tape must not stop session.ini or the other tapes.
# Opening a CLI tape calls save_all_tapes; --self-test itself does not quit-save.
save_home=$(mktemp -d)
save_data="$save_home/.local/share/lunduke-calculator"
mkdir -p "$save_data" "$save_home/.config/lunduke-calculator"
printf '%s\n' '# lunduke-calculator tape 1' 'tape-one' '1+1' > "$save_data/tape.txt"
mkdir "$save_data/tape-2.tape"
opened="$save_home/opened.tape"
printf '%s\n' '# lunduke-calculator tape 1' 'opened-line' '9+9' > "$opened"
rm -f "$save_data/session.ini"
set +e
save_out=$(HOME="$save_home" xvfb-run -a env LUNDUKE_CALC_SHOW=1 timeout 10 "$bin" --self-test "$opened" 2>&1)
save_status=$?
set -e
if [ "$save_status" -ne 0 ]; then
  rm -rf "$save_home"
  fail "save with one bad tape exited $save_status" "$save_out"
fi
if [ ! -f "$save_data/session.ini" ]; then
  rm -rf "$save_home"
  fail "session.ini was not written after a tape save failed" "$save_out"
fi
grep -F "tape-one" "$save_data/tape.txt" >/dev/null || {
  rm -rf "$save_home"
  fail "the remaining tape was not saved" "$save_out"
}
grep -F "count=3" "$save_data/session.ini" >/dev/null || {
  dump=$(cat "$save_data/session.ini")
  rm -rf "$save_home"
  fail "session.ini lost the open tape count" "$dump" "$save_out"
}
rm -rf "$save_home"

# Bug 3: a UTF-8 BOM header is recognized and the file is not given a second header.
bom_home=$(mktemp -d)
mkdir -p "$bom_home/.local/share/lunduke-calculator" "$bom_home/.config/lunduke-calculator"
bom_file="$bom_home/bom.tape"
printf '\357\273\277# lunduke-calculator tape 1\n2+2\n3+3\n' > "$bom_file"
set +e
bom_out=$(HOME="$bom_home" xvfb-run -a env LUNDUKE_CALC_SHOW=1 timeout 10 "$bin" --self-test "$bom_file" 2>&1)
bom_status=$?
set -e
if [ "$bom_status" -ne 0 ]; then
  rm -rf "$bom_home"
  fail "BOM tape failed to open" "$bom_out"
fi
printf '%s\n' "$bom_out" | grep -F "session_first0=2+2" >/dev/null || {
  rm -rf "$bom_home"
  fail "BOM tape did not recognize the header" "$bom_out"
}
printf '%s\n' "$bom_out" | grep -F "result=6" >/dev/null || {
  rm -rf "$bom_home"
  fail "BOM tape did not evaluate 3+3" "$bom_out"
}
printf '%s\n' "$bom_out" | grep -F "Unknown character" >/dev/null && {
  rm -rf "$bom_home"
  fail "BOM tape reported Unknown character" "$bom_out"
}
header_count=$(grep -c "lunduke-calculator tape" "$bom_file" || true)
if [ "$header_count" -ne 1 ]; then
  dump=$(cat "$bom_file")
  rm -rf "$bom_home"
  fail "BOM tape header count is $header_count" "$dump"
fi
grep -F "2+2" "$bom_file" >/dev/null || {
  rm -rf "$bom_home"
  fail "BOM tape lost its expression on open"
}
rm -rf "$bom_home"

# Bug 5: a NUL in a tape line stays visible and the error is not truncated.
nul_home=$(mktemp -d)
mkdir -p "$nul_home/.local/share/lunduke-calculator" "$nul_home/.config/lunduke-calculator"
nul_file="$nul_home/nul.tape"
printf '# lunduke-calculator tape 1\n2+2\000+9\n' > "$nul_file"
set +e
nul_out=$(HOME="$nul_home" xvfb-run -a env LUNDUKE_CALC_SHOW=1 timeout 10 "$bin" --self-test "$nul_file" 2>&1)
nul_status=$?
set -e
if [ "$nul_status" -ne 0 ]; then
  rm -rf "$nul_home"
  fail "NUL tape failed to open" "$nul_out"
fi
printf '%s\n' "$nul_out" | grep -F "session_last0=2+2" >/dev/null || {
  rm -rf "$nul_home"
  fail "NUL tape dump lost the line prefix" "$nul_out"
}
printf '%s\n' "$nul_out" | grep -F "+9" >/dev/null || {
  rm -rf "$nul_home"
  fail "NUL tape dump truncated the line at the NUL" "$nul_out"
}
printf '%s\n' "$nul_out" | grep -F "line=2+2" >/dev/null || {
  rm -rf "$nul_home"
  fail "NUL tape SHOW dump lost the line prefix" "$nul_out"
}
printf '%s\n' "$nul_out" | grep "line=.*+9" >/dev/null || {
  rm -rf "$nul_home"
  fail "NUL tape SHOW dump truncated the line at the NUL" "$nul_out"
}
printf '%s\n' "$nul_out" | grep -F "Unknown character" >/dev/null || {
  rm -rf "$nul_home"
  fail "NUL tape error was truncated or missing" "$nul_out"
}
printf '%s\n' "$nul_out" | grep -F "result=Unknown character '" >/dev/null || {
  rm -rf "$nul_home"
  fail "NUL tape error message was truncated" "$nul_out"
}
rm -rf "$nul_home"

# Float Inspector stays compact on a float64 subnormal 0x116C2.
float_home=$(mktemp -d)
mkdir -p "$float_home/.local/share/lunduke-calculator" "$float_home/.config/lunduke-calculator"
float_log=$(mktemp)
set +e
HOME="$float_home" xvfb-run -a env LUNDUKE_CALC_FACE=programmer LUNDUKE_CALC_TOOL=float \
  LUNDUKE_CALC_WORD=64 LUNDUKE_CALC_NOANIM=1 LUNDUKE_CALC_COMMIT=71362 \
  timeout 20 sh -c '
    matchbox-window-manager >/dev/null 2>&1 &
    wm=$!
    "$1" >"$2" 2>&1 &
    app=$!
    n=0
    while [ "$n" -lt 25 ]; do
      if timeout 1 xdotool search --name "Float Inspector" >/dev/null 2>&1; then
        break
      fi
      n=$((n + 1))
      sleep 0.2
    done
    fid=$(timeout 4 xdotool search --name "Float Inspector" | head -1)
    timeout 4 xdotool windowactivate --sync "$fid"
    timeout 4 xdotool windowfocus --sync "$fid"
    i=0
    while [ "$i" -lt 8 ]; do
      timeout 2 xdotool key --window "$fid" --clearmodifiers shift+Tab
      i=$((i + 1))
    done
    timeout 2 xdotool key --window "$fid" --clearmodifiers Right
    sleep 0.2
    timeout 2 xdotool key --window "$fid" --clearmodifiers space
    sleep 0.4
    eval $(xdotool getwindowgeometry --shell "$fid")
    echo "float_inspector=${WIDTH}x${HEIGHT}" >>"$2"
    kill "$app" 2>/dev/null || true
    wait "$app" 2>/dev/null || true
    kill "$wm" 2>/dev/null || true
  ' round7-float "$bin" "$float_log"
float_status=$?
set -e
float_out=$(cat "$float_log")
rm -f "$float_log"
if [ "$float_status" -ne 0 ]; then
  rm -rf "$float_home"
  fail "Float Inspector GUI run failed" "$float_out"
fi
float_size=$(printf '%s\n' "$float_out" | grep -F "float_inspector=" | tail -1)
float_w=${float_size#float_inspector=}
float_w=${float_w%x*}
float_h=${float_size##*x}
if [ -z "$float_w" ] || [ -z "$float_h" ]; then
  rm -rf "$float_home"
  fail "Float Inspector size was not reported" "$float_out"
fi
if [ "$float_w" -gt 650 ] || [ "$float_h" -gt 550 ]; then
  rm -rf "$float_home"
  fail "Float Inspector was ${float_w}x${float_h} on a float64 subnormal" "$float_out"
fi
rm -rf "$float_home"

echo "round7 ok"

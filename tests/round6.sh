#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# Round 6 regressions: Unicode errors, CLI directories, PDF failure, paths, paste.
set -eu
bin=${1:-}
if [ -z "$bin" ] || [ ! -x "$bin" ]; then
  echo "round6: missing calculator binary" >&2
  exit 1
fi

fail() {
  echo "round6: $1" >&2
  shift
  if [ "$#" -gt 0 ]; then
    printf '%s\n' "$@"
  fi
  exit 1
}

# Bug 7: a directory is not a tape file, with or without --self-test.
set +e
dir_out=$("$bin" /tmp 2>&1)
dir_status=$?
self_out=$("$bin" --self-test /tmp 2>&1)
self_status=$?
set -e
if [ "$dir_status" -eq 0 ]; then
  fail "directory CLI argument exited 0" "$dir_out"
fi
printf '%s\n' "$dir_out" | grep -F "lunduke-calculator:" >/dev/null || fail "directory CLI printed no error" "$dir_out"
if [ "$self_status" -eq 0 ]; then
  fail "directory --self-test exited 0" "$self_out"
fi
printf '%s\n' "$self_out" | grep -F "lunduke-calculator:" >/dev/null || fail "directory --self-test printed no error" "$self_out"

# Bug 8: a failed PDF export must exit 1.
set +e
pdf_fail_out=$(xvfb-run -a timeout 12 "$bin" --export-pdf /proc/nope.pdf 2>&1)
pdf_fail_status=$?
set -e
if [ "$pdf_fail_status" -eq 0 ]; then
  fail "export-pdf to an unwritable path exited 0" "$pdf_fail_out"
fi

# A valid PDF export still exits 0.
pdf_home=$(mktemp -d)
pdf_data="$pdf_home/.local/share/lunduke-calculator"
mkdir -p "$pdf_data" "$pdf_home/.config/lunduke-calculator"
printf '%s\n' '# lunduke-calculator tape 1' '2+2' > "$pdf_data/tape.txt"
pdf="$pdf_home/tape.pdf"
set +e
pdf_ok_out=$(HOME="$pdf_home" xvfb-run -a timeout 15 "$bin" --export-pdf "$pdf" 2>&1)
pdf_ok_status=$?
set -e
if [ "$pdf_ok_status" -ne 0 ] || [ ! -s "$pdf" ]; then
  rm -rf "$pdf_home"
  fail "valid export-pdf failed with status $pdf_ok_status" "$pdf_ok_out"
fi
rm -rf "$pdf_home"

# Bug 1: unknown Unicode and invalid UTF-8 must not crash the GUI.
uni_home=$(mktemp -d)
mkdir -p "$uni_home/.local/share/lunduke-calculator" "$uni_home/.config/lunduke-calculator"
set +e
uni_out=$(HOME="$uni_home" xvfb-run -a env LUNDUKE_CALC_SHOW=1 LUNDUKE_CALC_COMMIT='α' \
  timeout 8 "$bin" 2>&1 || true)
set -e
printf '%s\n' "$uni_out" | grep -F "Unknown character 'α'" >/dev/null || {
  rm -rf "$uni_home"
  fail "unknown alpha did not report a UTF-8 error" "$uni_out"
}
printf '%s\n' "$uni_out" | grep -E "AddressSanitizer|UndefinedBehaviorSanitizer|Invalid UTF-8|SEGV" >/dev/null && {
  rm -rf "$uni_home"
  fail "unknown alpha reported a sanitizer or UTF-8 crash" "$uni_out"
}
printf '%s\n' "$uni_out" | grep -F "result=Unknown character 'α'" >/dev/null || {
  rm -rf "$uni_home"
  fail "unknown alpha LCD/tape result was not the UTF-8 error" "$uni_out"
}
printf '# lunduke-calculator tape 1\n\3772+2\n' > "$uni_home/.local/share/lunduke-calculator/tape.txt"
set +e
bad_out=$(HOME="$uni_home" xvfb-run -a env LUNDUKE_CALC_SHOW=1 timeout 10 "$bin" --self-test 2>&1)
bad_status=$?
set -e
rm -rf "$uni_home"
if [ "$bad_status" -ne 0 ]; then
  fail "invalid UTF-8 tape crashed or exited $bad_status" "$bad_out"
fi
printf '%s\n' "$bad_out" | grep -E "AddressSanitizer|UndefinedBehaviorSanitizer|Invalid UTF-8|SEGV" >/dev/null && \
  fail "invalid UTF-8 tape reported a sanitizer or crash" "$bad_out"

# Bug 4: a symlink and its target are the same open tape.
sym_home=$(mktemp -d)
sym_data="$sym_home/.local/share/lunduke-calculator"
mkdir -p "$sym_data" "$sym_home/.config/lunduke-calculator"
real="$sym_home/a.tape"
link="$sym_home/link.tape"
printf '%s\n' '# lunduke-calculator tape 1' 'opened-real' '4+4' > "$real"
ln -s a.tape "$link"
set +e
open_real=$(HOME="$sym_home" xvfb-run -a env LUNDUKE_CALC_SHOW=1 timeout 10 "$bin" --self-test "$real" 2>&1)
open_real_status=$?
set -e
if [ "$open_real_status" -ne 0 ]; then
  rm -rf "$sym_home"
  fail "opening the real tape failed" "$open_real"
fi
printf '%s\n' "$open_real" | grep -F "session_docs=1" >/dev/null || {
  rm -rf "$sym_home"
  fail "opening the real tape did not keep a single tab" "$open_real"
}
set +e
open_link=$(HOME="$sym_home" xvfb-run -a env LUNDUKE_CALC_SHOW=1 timeout 10 "$bin" --self-test "$link" 2>&1)
open_link_status=$?
set -e
if [ "$open_link_status" -ne 0 ]; then
  rm -rf "$sym_home"
  fail "opening the symlink tape failed" "$open_link"
fi
printf '%s\n' "$open_link" | grep -F "session_docs=1" >/dev/null || {
  rm -rf "$sym_home"
  fail "symlink open duplicated the real tape tab" "$open_link"
}
if [ ! -L "$link" ]; then
  rm -rf "$sym_home"
  fail "saving replaced the tape symlink with a regular file"
fi
grep -F "4+4" "$real" >/dev/null || {
  rm -rf "$sym_home"
  fail "saving through the symlink did not update the target"
}
rm -rf "$sym_home"

# Bug 5: a read-only tape is left untouched on quit.
ro_home=$(mktemp -d)
ro_data="$ro_home/.local/share/lunduke-calculator"
mkdir -p "$ro_data" "$ro_home/.config/lunduke-calculator"
ro_file="$ro_home/locked.tape"
printf '%s\n' '# lunduke-calculator tape 1' 'keep-readonly' '1+1' > "$ro_file"
chmod 444 "$ro_file"
ino_before=$(stat -c %i "$ro_file")
set +e
ro_out=$(HOME="$ro_home" xvfb-run -a env LUNDUKE_CALC_SHOW=1 timeout 10 "$bin" --self-test "$ro_file" 2>&1)
ro_status=$?
set -e
ino_after=$(stat -c %i "$ro_file")
mode_after=$(stat -c %a "$ro_file")
if [ "$ro_status" -ne 0 ]; then
  chmod 644 "$ro_file" 2>/dev/null || true
  rm -rf "$ro_home"
  fail "opening a read-only tape failed" "$ro_out"
fi
if [ "$mode_after" != "444" ]; then
  chmod 644 "$ro_file" 2>/dev/null || true
  rm -rf "$ro_home"
  fail "quit changed the read-only tape mode to $mode_after"
fi
if [ "$ino_before" != "$ino_after" ]; then
  chmod 644 "$ro_file" 2>/dev/null || true
  rm -rf "$ro_home"
  fail "quit replaced the read-only tape inode"
fi
grep -F "keep-readonly" "$ro_file" >/dev/null || {
  chmod 644 "$ro_file" 2>/dev/null || true
  rm -rf "$ro_home"
  fail "quit overwrote the read-only tape contents"
}
chmod 644 "$ro_file"
rm -rf "$ro_home"

# Bug 6: algebraic memory stays with its tape tab.
mem_home=$(mktemp -d)
mem_data="$mem_home/.local/share/lunduke-calculator"
mkdir -p "$mem_data" "$mem_home/.config/lunduke-calculator"
mem_log=$(mktemp)
set +e
HOME="$mem_home" xvfb-run -a env LUNDUKE_CALC_FACE=scientific LUNDUKE_CALC_TAPE=1 LUNDUKE_CALC_NOANIM=1 \
  timeout 16 sh -c '
    matchbox-window-manager >/dev/null 2>&1 &
    wm=$!
    "$1" >"$2" 2>&1 &
    app=$!
    sleep 1
    timeout 4 xdotool search --name "Lunduke Calculator" windowactivate --sync
    timeout 4 xdotool type --delay 40 "42"
    timeout 4 xdotool key --clearmodifiers Return
    sleep 0.3
    wid=$(timeout 4 xdotool search --name "Lunduke Calculator" | head -1)
    timeout 4 xdotool mousemove --window "$wid" 350 420 click 1
    sleep 0.3
    timeout 4 xdotool key --clearmodifiers ctrl+n
    sleep 0.4
    timeout 4 xdotool mousemove --window "$wid" 350 465 click 1
    sleep 0.3
    timeout 4 xdotool key --clearmodifiers Return
    sleep 0.3
    timeout 4 xdotool key --clearmodifiers ctrl+q
    sleep 0.4
    kill "$app" 2>/dev/null || true
    wait "$app" 2>/dev/null || true
    kill "$wm" 2>/dev/null || true
  ' round6-mem "$bin" "$mem_log"
mem_status=$?
set -e
if [ "$mem_status" -ne 0 ]; then
  mem_dump=$(cat "$mem_log")
  rm -f "$mem_log"
  rm -rf "$mem_home"
  fail "memory tab GUI run failed" "$mem_dump"
fi
if [ -f "$mem_data/tape-2.tape" ] && grep -E "^42$" "$mem_data/tape-2.tape" >/dev/null; then
  mem_dump=$(cat "$mem_data/tape-2.tape")
  rm -f "$mem_log"
  rm -rf "$mem_home"
  fail "MR on Tape 2 recalled Tape 1 memory" "$mem_dump"
fi
rm -f "$mem_log"
rm -rf "$mem_home"

echo "round6 ok"

#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# Round 5 regressions: multi-tab quit, CLI open, missing file, PDF export, paste.
set -eu
bin=${1:-}
if [ -z "$bin" ] || [ ! -x "$bin" ]; then
  echo "round5: missing calculator binary" >&2
  exit 1
fi

home=$(mktemp -d)
trap 'rm -rf "$home"' EXIT
data="$home/.local/share/lunduke-calculator"
mkdir -p "$data" "$home/.config/lunduke-calculator"

fail() {
  echo "round5: $1" >&2
  shift
  if [ "$#" -gt 0 ]; then
    printf '%s\n' "$@"
  fi
  exit 1
}

# Bug 9: a missing CLI tape path must fail before the GUI starts.
set +e
missing_out=$("$bin" "$home/does-not-exist.tape" 2>&1)
missing_status=$?
set -e
if [ "$missing_status" -eq 0 ]; then
  fail "missing CLI tape exited 0" "$missing_out"
fi
printf '%s\n' "$missing_out" | grep -F "lunduke-calculator:" >/dev/null || fail "missing CLI tape printed no error" "$missing_out"

# Bug 1: quitting a restored 2-tape session with active=0 must not crash.
printf '%s\n' '# lunduke-calculator tape 1' '2+2' > "$data/tape.txt"
printf '%s\n' '# lunduke-calculator tape 1' '3+3' > "$data/tape-2.tape"
cat > "$data/session.ini" <<'EOF'
[session]
count=2
active=0
title0=Tape
title1=Tape 2
path0=
path1=
EOF
set +e
quit_out=$(HOME="$home" xvfb-run -a env LUNDUKE_CALC_SHOW=1 timeout 10 "$bin" --self-test 2>&1)
quit_status=$?
set -e
if [ "$quit_status" -ne 0 ]; then
  fail "2-tape active=0 quit failed with status $quit_status" "$quit_out"
fi
printf '%s\n' "$quit_out" | grep -E "AddressSanitizer|UndefinedBehaviorSanitizer|ERROR: AddressSanitizer|heap-use-after-free|SEGV" >/dev/null && \
  fail "2-tape quit reported a sanitizer or crash" "$quit_out"
printf '%s\n' "$quit_out" | grep -F "session_docs=2" >/dev/null || fail "2-tape session was not restored" "$quit_out"

# Bug 2: CLI tape open restores the session, then opens the file as its own tab.
opened="$home/opened.tape"
printf '%s\n' '# lunduke-calculator tape 1' 'opened-line' '9+9' > "$opened"
printf '%s\n' '# lunduke-calculator tape 1' 'tape-one' > "$data/tape.txt"
printf '%s\n' '# lunduke-calculator tape 1' 'tape-two' > "$data/tape-2.tape"
cat > "$data/session.ini" <<'EOF'
[session]
count=2
active=1
title0=Tape
title1=Tape 2
path0=
path1=
EOF
set +e
cli_out=$(HOME="$home" xvfb-run -a env LUNDUKE_CALC_SHOW=1 timeout 10 "$bin" --self-test "$opened" 2>&1)
cli_status=$?
set -e
if [ "$cli_status" -ne 0 ]; then
  fail "CLI tape open quit failed with status $cli_status" "$cli_out"
fi
printf '%s\n' "$cli_out" | grep -F "session_docs=3" >/dev/null || fail "CLI open did not keep restored tapes" "$cli_out"
printf '%s\n' "$cli_out" | grep -F "session_last0=tape-one" >/dev/null || fail "CLI open overwrote Tape 1" "$cli_out"
printf '%s\n' "$cli_out" | grep -F "session_last1=tape-two" >/dev/null || fail "CLI open lost Tape 2" "$cli_out"
printf '%s\n' "$cli_out" | grep -F "session_last2=9+9" >/dev/null || fail "CLI open did not load opened.tape" "$cli_out"
printf '%s\n' "$cli_out" | grep -F "session_active=2" >/dev/null || fail "CLI open did not activate the opened tape" "$cli_out"
printf '%s\n' "$cli_out" | grep -F "session_title2=opened.tape" >/dev/null || fail "CLI open did not keep the file title" "$cli_out"
grep -F "tape-one" "$data/tape.txt" >/dev/null || fail "CLI open overwrote tape.txt on disk"

# Opening the same path again focuses the existing tab.
cat > "$data/session.ini" <<EOF
[session]
count=3
active=0
title0=Tape
title1=Tape 2
title2=opened.tape
path0=
path1=
path2=$opened
EOF
printf '%s\n' '# lunduke-calculator tape 1' 'opened-line' '9+9' > "$data/tape-3.tape"
set +e
focus_out=$(HOME="$home" xvfb-run -a env LUNDUKE_CALC_SHOW=1 timeout 10 "$bin" --self-test "$opened" 2>&1)
focus_status=$?
set -e
if [ "$focus_status" -ne 0 ]; then
  fail "CLI reopen quit failed with status $focus_status" "$focus_out"
fi
printf '%s\n' "$focus_out" | grep -F "session_docs=3" >/dev/null || fail "CLI reopen duplicated an open tape" "$focus_out"
printf '%s\n' "$focus_out" | grep -F "session_active=2" >/dev/null || fail "CLI reopen did not focus the open tape" "$focus_out"

# Bugs 6 and 7: --export-pdf waits for restored results and skips comment '=' lines.
pdf_home=$(mktemp -d)
pdf_data="$pdf_home/.local/share/lunduke-calculator"
mkdir -p "$pdf_data" "$pdf_home/.config/lunduke-calculator"
cat > "$pdf_data/tape.txt" <<'EOF'
# lunduke-calculator tape 1
# Heading
// a comment
1/3
2+2
-42
EOF
pdf="$pdf_home/tape.pdf"
set +e
pdf_out=$(HOME="$pdf_home" xvfb-run -a timeout 15 "$bin" --export-pdf "$pdf" 2>&1)
pdf_status=$?
set -e
if [ "$pdf_status" -ne 0 ] || [ ! -s "$pdf" ]; then
  rm -rf "$pdf_home"
  fail "export-pdf failed with status $pdf_status" "$pdf_out"
fi
text=$(pdftotext -layout "$pdf" -)
rm -rf "$pdf_home"
printf '%s\n' "$text" | grep -F "1/3" >/dev/null || fail "PDF missing 1/3" "$text"
printf '%s\n' "$text" | grep -E "0\\.3|1/3" >/dev/null || fail "PDF missing evaluated 1/3 result" "$text"
printf '%s\n' "$text" | grep -F "4" >/dev/null || fail "PDF missing 2+2 result" "$text"
printf '%s\n' "$text" | grep -F -- "-42" >/dev/null || fail "PDF missing -42" "$text"
printf '%s\n' "$text" | grep -E "^[[:space:]]*=[[:space:]]*$" >/dev/null && fail "PDF drew a blank = line" "$text"
printf '%s\n' "$text" | grep -A1 -F "// a comment" | grep -E "=" >/dev/null && fail "PDF drew = under a comment" "$text"
printf '%s\n' "$text" | grep -A1 -F "# Heading" | grep -E "=" >/dev/null && fail "PDF drew = under a heading" "$text"

# Bug 5: File → Recent focuses an already-open tape instead of duplicating it.
recent_home=$(mktemp -d)
recent_data="$recent_home/.local/share/lunduke-calculator"
recent_conf="$recent_home/.config/lunduke-calculator"
mkdir -p "$recent_data" "$recent_conf"
recent_file="$recent_home/recent.tape"
printf '%s\n' '# lunduke-calculator tape 1' 'recent-line' > "$recent_file"
printf '%s\n' '# lunduke-calculator tape 1' 'keep-me' > "$recent_data/tape.txt"
cat > "$recent_data/session.ini" <<EOF
[session]
count=2
active=1
title0=Tape
title1=recent.tape
path0=
path1=$recent_file
EOF
printf '%s\n' '# lunduke-calculator tape 1' 'recent-line' > "$recent_data/tape-2.tape"
cat > "$recent_conf/settings.ini" <<EOF
[general]
recent1=$recent_file
show_tape=true
EOF
recent_log=$(mktemp)
set +e
HOME="$recent_home" xvfb-run -a env LUNDUKE_CALC_TAPE=1 LUNDUKE_CALC_NOANIM=1 LUNDUKE_CALC_SHOW=1 \
  timeout 16 sh -c '
    matchbox-window-manager >/dev/null 2>&1 &
    wm=$!
    "$1" >"$2" 2>&1 &
    app=$!
    sleep 1
    timeout 4 xdotool search --name "Lunduke Calculator" windowactivate --sync
    timeout 4 xdotool key --clearmodifiers alt+f
    sleep 0.2
    timeout 4 xdotool key --clearmodifiers r
    sleep 0.2
    timeout 4 xdotool key --clearmodifiers Return
    sleep 0.4
    timeout 4 xdotool key --clearmodifiers ctrl+q
    sleep 0.4
    kill "$app" 2>/dev/null || true
    wait "$app" 2>/dev/null || true
    kill "$wm" 2>/dev/null || true
  ' round5-recent "$bin" "$recent_log"
recent_status=$?
set -e
if [ "$recent_status" -ne 0 ]; then
  recent_dump=$(cat "$recent_log")
  rm -f "$recent_log"
  rm -rf "$recent_home"
  fail "Recent reopen GUI run failed" "$recent_dump"
fi
# Relaunch and confirm the already-open recent file did not become a third tab.
set +e
recent_out=$(HOME="$recent_home" xvfb-run -a env LUNDUKE_CALC_SHOW=1 timeout 10 "$bin" --self-test 2>&1)
set -e
rm -f "$recent_log"
rm -rf "$recent_home"
printf '%s\n' "$recent_out" | grep -F "session_docs=2" >/dev/null || fail "File Recent duplicated an open tape" "$recent_out"

echo "round5 ok"

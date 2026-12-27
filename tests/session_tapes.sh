#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# Extra session tapes must survive relaunch, stay in order, and stay gone after close.
set -eu
bin=${1:-}
if [ -z "$bin" ] || [ ! -x "$bin" ]; then
  echo "session-tapes: missing calculator binary" >&2
  exit 1
fi

home=$(mktemp -d)
trap 'rm -rf "$home"' EXIT
data="$home/.local/share/lunduke-calculator"
mkdir -p "$data" "$home/.config/lunduke-calculator"

dump_session() {
  HOME="$home" xvfb-run -a env LUNDUKE_CALC_SHOW=1 timeout 8 "$bin" --self-test 2>&1 || true
}

# Fresh launch with only tape.txt still restores a single tape.
printf '%s\n' '# lunduke-calculator tape 1' '2+2' > "$data/tape.txt"
out=$(dump_session)
printf '%s\n' "$out" | grep -F "session_docs=1" >/dev/null || {
  echo "session-tapes: single tape.txt did not restore one tape"
  printf '%s\n' "$out"
  exit 1
}
printf '%s\n' "$out" | grep -F "session_last0=2+2" >/dev/null || {
  echo "session-tapes: tape.txt contents were not restored"
  printf '%s\n' "$out"
  exit 1
}

# Two extra tapes plus a saved active index.
printf '%s\n' '# lunduke-calculator tape 1' '3+3' > "$data/tape-2.tape"
printf '%s\n' '# lunduke-calculator tape 1' '4+4' > "$data/tape-3.tape"
cat > "$data/session.ini" <<'EOF'
[session]
count=3
active=2
title0=Tape
title1=Tape 2
title2=Tape 3
path0=
path1=
path2=
EOF
out=$(dump_session)
printf '%s\n' "$out" | grep -F "session_docs=3" >/dev/null || {
  echo "session-tapes: extra tapes were not restored"
  printf '%s\n' "$out"
  exit 1
}
printf '%s\n' "$out" | grep -F "session_active=2" >/dev/null || {
  echo "session-tapes: active tape index was not restored"
  printf '%s\n' "$out"
  exit 1
}
printf '%s\n' "$out" | grep -F "session_last0=2+2" >/dev/null || {
  echo "session-tapes: first tape order was lost"
  printf '%s\n' "$out"
  exit 1
}
printf '%s\n' "$out" | grep -F "session_last1=3+3" >/dev/null || {
  echo "session-tapes: tape-2.tape was not restored"
  printf '%s\n' "$out"
  exit 1
}
printf '%s\n' "$out" | grep -F "session_last2=4+4" >/dev/null || {
  echo "session-tapes: tape-3.tape was not restored"
  printf '%s\n' "$out"
  exit 1
}

# Close the active extra tape with Ctrl+W, then quit so the session is rewritten.
close_log=$(mktemp)
HOME="$home" xvfb-run -a env LUNDUKE_CALC_TAPE=1 LUNDUKE_CALC_NOANIM=1 \
  timeout 20 sh -c '
    matchbox-window-manager >/dev/null 2>&1 &
    wm=$!
    "$1" >"$2" 2>&1 &
    app=$!
    n=0
    while [ "$n" -lt 25 ]; do
      if timeout 1 xdotool search --name "Lunduke Calculator" >/dev/null 2>&1; then
        break
      fi
      n=$((n + 1))
      sleep 0.2
    done
    timeout 4 xdotool search --name "Lunduke Calculator" windowactivate --sync
    sleep 0.3
    timeout 4 xdotool key --clearmodifiers ctrl+w
    sleep 0.4
    timeout 4 xdotool key --clearmodifiers ctrl+q
    sleep 0.5
    kill "$app" 2>/dev/null || true
    wait "$app" 2>/dev/null || true
    kill "$wm" 2>/dev/null || true
  ' session-close "$bin" "$close_log"
rm -f "$close_log"

if [ -f "$data/tape-3.tape" ]; then
  echo "session-tapes: closed tape-3.tape was left on disk"
  ls -l "$data"
  exit 1
fi

out=$(dump_session)
printf '%s\n' "$out" | grep -F "session_docs=2" >/dev/null || {
  echo "session-tapes: closed extra tape resurrected"
  printf '%s\n' "$out"
  ls -l "$data" || true
  exit 1
}
printf '%s\n' "$out" | grep -F "session_last1=3+3" >/dev/null || {
  echo "session-tapes: remaining extra tape was lost after close"
  printf '%s\n' "$out"
  exit 1
}

echo "session tapes ok"

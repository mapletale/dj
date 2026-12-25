#!/bin/bash
# Installs the package on a clean system, starts the program from it, plays a record and quits.
# Run as root in a fresh container: linux-smoke.sh [package.deb]. Without a package it tries the installed program.
set -euo pipefail
export DEBIAN_FRONTEND=noninteractive
apt-get update -qq
[ $# = 0 ] || apt-get install -y -qq "$(realpath "$1")" > /tmp/install.txt 2>&1 || { tail -30 /tmp/install.txt; exit 1; }
echo "Installed on $(. /etc/os-release; echo "$PRETTY_NAME")"
ldd "$(command -v dornix-jukebox)" | grep "not found" && exit 1
apt-get install -y -qq xvfb xdotool > /tmp/install.txt 2>&1 || { tail -30 /tmp/install.txt; exit 1; }

work=$(mktemp -d)
export JUKEBOX_HOME=$work/home JUKEBOX_VERBOSE=1 LANG=C.UTF-8 DISPLAY=:77 QT_QPA_PLATFORM=xcb XDG_RUNTIME_DIR=$work
mkdir -p "$JUKEBOX_HOME" "$work/music/Silence"
# Sixty seconds of quiet, 8 kHz, 16 bit, one channel.
{ printf 'RIFF\x24\xa6\x0e\x00WAVEfmt \x10\0\0\0\x01\0\x01\0\x40\x1f\0\0\x80\x3e\0\0\x02\0\x10\0data\0\xa6\x0e\x00'
  head -c 960000 /dev/zero; } > "$work/music/Silence/01 Quiet.wav"
echo "{\"root\":\"$work/music\"}" > "$JUKEBOX_HOME/settings.json"
printf 'ao=null\nlog-file=%s/mpv.txt\n' "$work" > "$JUKEBOX_HOME/mpv.conf"

fail() { echo "$1"; cat "$JUKEBOX_HOME/jukebox.log" "$work/out.txt"; exit 1; }
Xvfb $DISPLAY -screen 0 1280x720x24 > /dev/null 2>&1 & screen=$!
trap 'kill $screen' EXIT
sleep 2
dornix-jukebox > "$work/out.txt" 2>&1 & program=$!
sleep 12
kill -0 $program 2> /dev/null || fail "The program ended by itself"
[ ! -e "$JUKEBOX_HOME/starting" ] || fail "The first picture never appeared"
grep -q "fonts are missing" "$JUKEBOX_HOME/jukebox.log" && fail "The fonts were not found"
xdotool key Return
sleep 6
grep -q "AO: \[null\] 8000Hz" "$work/mpv.txt" || { tail -20 "$work/mpv.txt"; fail "The record does not play"; }
echo "--- while playing"; cat "$JUKEBOX_HOME/jukebox.log"
xdotool key ctrl+q
for _ in $(seq 16); do kill -0 $program 2> /dev/null || break; sleep .5; done
kill -0 $program 2> /dev/null && fail "The program did not close"
wait $program || fail "The program closed with an error"
echo "Works."

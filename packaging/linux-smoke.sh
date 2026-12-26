#!/bin/bash
# Installs the package on a clean system, starts the program from it, plays a record and quits.
# Run as root in a fresh container: linux-smoke.sh [package.deb | file.AppImage]. Without one it tries the installed program.
set -euo pipefail

quietly() { "$@" > /tmp/install.txt 2>&1 || { tail -30 /tmp/install.txt; exit 1; }; }
program=dornix-jukebox
if [[ ${1:-} = *.AppImage ]]; then
  # Any system. It gets what every desktop has: a screen, OpenGL and sound. All the rest must be in the file.
  program=$(realpath "$1")
  chmod +x "$program"
  if command -v apt-get > /dev/null; then
    export DEBIAN_FRONTEND=noninteractive
    quietly apt-get update
    quietly apt-get install -y --no-install-recommends xvfb xdotool libgl1 libegl1 libasound2-data libfontconfig1 libharfbuzz0b \
      libfribidi0 libx11-xcb1 libwayland-client0 fuse3 "$(apt-cache show libasound2t64 > /dev/null 2>&1 && echo libasound2t64 || echo libasound2)"
  elif command -v dnf > /dev/null; then
    quietly dnf install -y xorg-x11-server-Xvfb xdotool libglvnd-glx libglvnd-egl alsa-lib fontconfig harfbuzz fribidi libX11-xcb libwayland-client fuse3
  elif command -v pacman > /dev/null; then
    quietly pacman -Syu --noconfirm xorg-server-xvfb xdotool libglvnd alsa-lib fontconfig harfbuzz fribidi libx11 wayland fuse3
  else
    quietly zypper --non-interactive install xorg-x11-server-Xvfb xdotool libglvnd Mesa-libGL1 Mesa-libEGL1 Mesa-dri libasound2 libfontconfig1 libharfbuzz0 libfribidi0 libX11-xcb1 libwayland-client0 fuse3 gawk
  fi
else
  export DEBIAN_FRONTEND=noninteractive
  quietly apt-get update
  if [ $# != 0 ]; then
    quietly apt-get install -y "$(realpath "$1")"
    program=dj   # the short name leads to the same program
    [ "$(readlink -f "$(command -v dj)")" = "$(command -v dornix-jukebox)" ] || { echo "No command dj"; exit 1; }
  fi
  ldd "$(command -v dornix-jukebox)" | grep "not found" && exit 1
  quietly apt-get install -y xvfb xdotool
fi
echo "Trying it on $(. /etc/os-release; echo "$PRETTY_NAME")"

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
"$program" > "$work/out.txt" 2>&1 & running=$!
sleep 12
kill -0 $running 2> /dev/null || fail "The program ended by itself"
[ ! -e "$JUKEBOX_HOME/starting" ] || fail "The first picture never appeared"
grep -q "fonts are missing" "$JUKEBOX_HOME/jukebox.log" && fail "The fonts were not found"
xdotool key Return
sleep 6
grep -q "AO: \[null\] 8000Hz" "$work/mpv.txt" || { tail -20 "$work/mpv.txt"; fail "The record does not play"; }
echo "--- while playing"; cat "$JUKEBOX_HOME/jukebox.log"
xdotool key ctrl+q
for _ in $(seq 16); do kill -0 $running 2> /dev/null || break; sleep .5; done
kill -0 $running 2> /dev/null && fail "The program did not close"
wait $running || fail "The program closed with an error"
echo "Works."

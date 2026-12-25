#!/bin/bash
# Lets the real program play for hours and watches its memory.
#   tests/soak.sh build/release/dornix-jukebox 300        (minutes)
# Needs Xvfb, xdotool and ffmpeg. With SPEED=5 a record takes a fifth of its time.
# Every ten minutes somebody stops the record, turns the shelf, asks for a fresh look into the
# folder and adds an album.
set -euo pipefail
program=$(realpath "$1") minutes=$2
work=$(mktemp -d)
export JUKEBOX_HOME=$work/home JUKEBOX_RENDER=${JUKEBOX_RENDER:-raster} DISPLAY=${SOAK_DISPLAY:-:78} QT_QPA_PLATFORM=xcb LANG=C.UTF-8 XDG_RUNTIME_DIR=$work
mkdir -p "$JUKEBOX_HOME" "$work/music"
album() {
  mkdir -p "$work/music/Artist $1 - $((1950 + $1 % 70)) - Record $1"
  local i
  for i in 1 2 3 4; do
    ffmpeg -v error -f lavfi -i "sine=$((220 + i * 40)):d=$((15 + i * 5))" -metadata "title=Song $i" -metadata "track=$i" \
      "$work/music/Artist $1 - $((1950 + $1 % 70)) - Record $1/$i.$2" < /dev/null
  done
}
types=(flac mp3 ogg wav m4a)
for n in $(seq 1 30); do album "$n" "${types[n % 5]}"; done
echo "{\"root\":\"$work/music\",\"endless\":true}" > "$JUKEBOX_HOME/settings.json"
printf 'ao=null\nspeed=%s\n' "${SPEED:-1}" > "$JUKEBOX_HOME/mpv.conf"

Xvfb "$DISPLAY" -screen 0 1280x720x24 > /dev/null 2>&1 & screen=$!
trap 'kill $screen 2> /dev/null; [ -z "${running:-}" ] || kill $running 2> /dev/null || true' EXIT
sleep 2
"$program" > "$work/out.txt" 2>&1 & running=$!
fail() { echo "FAILED: $1"; tail -40 "$JUKEBOX_HOME/jukebox.log" "$work/out.txt"; exit 1; }
memory() { awk '/VmRSS/{print int($2 / 1024)}' "/proc/$1/status"; }

sleep 15
xdotool key Return
base=0 same=0 was=
for m in $(seq 1 "$minutes"); do
  sleep 60
  kill -0 $running 2> /dev/null || fail "the program is gone after $m minutes"
  now=$(memory $running)
  state=$(cat "$JUKEBOX_HOME/session.json" 2> /dev/null || echo none) # the place in the music
  if [ "$state" = "$was" ] || [ "$state" = none ]; then same=$((same + 1)); else same=0; fi
  was=$state
  [ $same -lt 4 ] || fail "no music for four minutes"
  [ "$m" -ne 25 ] || base=$now
  if [ "$m" -gt 25 ] && [ "$now" -gt $((base + 100)) ]; then fail "memory grows: $base MB after 25 minutes, $now MB now"; fi
  if [ $((m % 10)) = 0 ]; then
    kids=$(for p in $(pgrep -P $running); do printf '%s ' "$(memory "$p")"; done)
    echo "$m min: $now MB, helpers $kids MB, $(ls /proc/$running/fd | wc -l) files, $(ls /proc/$running/task | wc -l) threads"
    xdotool key Escape; sleep 3
    xdotool key Next Right F5; sleep 2
    [ "$m" -gt 300 ] || album $((30 + m / 10)) flac
    xdotool key Return
  fi
done
grep -E "stuck|stopped at|crash|failed" "$JUKEBOX_HOME/jukebox.log" && fail "something is in the log"
xdotool key ctrl+q
for _ in $(seq 20); do kill -0 $running 2> /dev/null || break; sleep .5; done
kill -0 $running 2> /dev/null && fail "the program did not close"
wait $running || fail "the program closed with an error"
running=
echo "Played for $minutes minutes."

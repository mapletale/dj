#!/bin/bash
# Puts Qt, mpv and FFmpeg inside the application: macos-package.sh <build folder> <output folder>
set -euo pipefail
build=$1 out=$2
app="$out/Dornix Jukebox.app"
rm -rf "$out"
mkdir -p "$out"
cp -R "$build/Dornix Jukebox.app" "$out/"
cp THIRD-PARTY.txt "$app/Contents/Resources/"
cp assets/fonts/LICENSES.txt "$app/Contents/Resources/fonts-licenses.txt"
prefix=$(brew --prefix)
PATH="$prefix/bin:$(brew --prefix qt)/bin:$PATH" macdeployqt "$app" -libpath="$prefix/lib" -verbose=1 2>&1 | grep -v "Cannot resolve rpath" | tail -20 || true
codesign --force --deep --sign - "$app"

# Nothing may point outside the application any more.
bad=0
while IFS= read -r f; do
  if otool -L "$f" | tail -n +2 | grep -E "$prefix|/usr/local/" ; then echo "  in $f"; bad=1; fi
done < <(find "$app" -type f \( -name '*.dylib' -o -perm -111 \))
[ $bad = 0 ] || { echo "libraries were left behind"; exit 1; }

# Does it start?
export JUKEBOX_HOME="$(mktemp -d)"
"$app/Contents/MacOS/Dornix Jukebox" &
pid=$!
sleep 12
cat "$JUKEBOX_HOME/jukebox.log"
kill -0 $pid || { echo "the program ended by itself"; exit 1; }
[ ! -e "$JUKEBOX_HOME/starting" ] || echo "note: no picture yet, the build machine may have no screen"
if [ -n "${JUKEBOX_PICTURES:-}" ]; then mkdir -p "$JUKEBOX_PICTURES"; screencapture -x "$JUKEBOX_PICTURES/real-screen.png" || true; fi
kill $pid
wait $pid || true

ditto -c -k --keepParent "$app" "$out/Dornix-Jukebox-macOS-$(uname -m).zip"
ls -lh "$out"

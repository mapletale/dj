#!/bin/bash
# Puts Qt, mpv and FFmpeg inside the application: macos-package.sh <build folder> <output folder>
set -euo pipefail
build=$1 out=$2
app="$out/Dornix Jukebox.app"
rm -rf "$out"
mkdir -p "$out"
cp -R "$build/Dornix Jukebox.app" "$out/"
cp LICENSE THIRD-PARTY.txt "$app/Contents/Resources/"
cp assets/fonts/LICENSES.txt "$app/Contents/Resources/fonts-licenses.txt"
prefix=$(brew --prefix)
PATH="$prefix/bin:$(brew --prefix qt)/bin:$PATH" macdeployqt "$app" -libpath="$prefix/lib" -verbose=1 2>&1 | grep -v "Cannot resolve rpath" | tail -20 || true
# Which libraries these are.
{ echo "Libraries from Homebrew. Sources: https://formulae.brew.sh"; echo; brew list --versions --formula; } > "$app/Contents/Resources/LIBRARIES.txt"

# The program needs the newest system that any of its libraries needs. A Mac with an older one says
# so then, instead of a crash.
oldest=$(find "$app" -type f \( -name '*.dylib' -o -perm -111 \) -exec otool -l {} + |
  awk '$1 == "minos" { print $2 }' | sort -t. -k1,1n -k2,2n | tail -1)
echo "Needs macOS $oldest"
/usr/libexec/PlistBuddy -c "Set :LSMinimumSystemVersion $oldest" "$app/Contents/Info.plist"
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

# A disk image with the usual picture: the program beside the folder where it belongs.
mkdir "$out/image"
mv "$app" "$out/image/"
ln -s /Applications "$out/image/Applications"
image="$out/dornix-jukebox-macos-$(uname -m).dmg"
for try in 1 2 3 4 5; do   # the system sometimes keeps the new disk busy
  hdiutil create -volname "Dornix Jukebox" -srcfolder "$out/image" -fs HFS+ -format UDZO -ov "$image" && break
  [ $try != 5 ] || exit 1
  sleep 5
done

# What a person gets out of it must still carry a whole signature: a broken one cannot be allowed at all.
place=$(mktemp -d)
hdiutil attach -nobrowse -readonly -mountpoint "$place" "$image"
codesign --verify --deep --strict "$place/Dornix Jukebox.app"
hdiutil detach "$place"
rm -rf "$out/image"
ls -lh "$out"

#!/bin/bash
# Puts the program and every library it needs into one folder that runs on any Windows 10 or 11.
# Runs in the MSYS2 UCRT64 shell: windows-package.sh <build folder> <output folder>
set -euo pipefail
build=$1 out=$2
rm -rf "$out"
mkdir -p "$out"
cp "$build/dornix-jukebox.exe" THIRD-PARTY.txt "$out/"
cp LICENSE "$out/LICENSE.txt"
cp assets/fonts/LICENSES.txt "$out/fonts-licenses.txt"
strip "$out/dornix-jukebox.exe"
windeployqt6 --no-translations --no-compiler-runtime "$out/dornix-jukebox.exe"

# Qt's tool knows only Qt. Follow the rest of the libraries until nothing is missing.
while :; do
  added=0
  for f in "$out"/*.exe "$out"/*.dll "$out"/*/*.dll; do
    [ -e "$f" ] || continue
    for dll in $(objdump -p "$f" | sed -n 's/.*DLL Name: //p'); do
      if [ ! -e "$out/$dll" ] && [ -e "$MINGW_PREFIX/bin/$dll" ]; then
        cp "$MINGW_PREFIX/bin/$dll" "$out/"
        added=1
      fi
    done
  done
  [ $added = 1 ] || break
done
# Which libraries these are, and from which source packages they were built.
{ echo "Libraries from MSYS2. Sources: https://packages.msys2.org and https://repo.msys2.org/mingw/sources/"; echo
  for f in "$out"/*.dll; do
    [ ! -e "$MINGW_PREFIX/bin/${f##*/}" ] || echo "$MINGW_PREFIX/bin/${f##*/}"
  done | xargs pacman -Qqo | sort -u | xargs pacman -Q
} > "$out/LIBRARIES.txt"
du -sh "$out"

#!/bin/bash
# Puts the program and every library it needs into one folder that runs on any Windows 10 or 11.
# Runs in the MSYS2 UCRT64 shell: windows-package.sh <build folder> <output folder>
set -euo pipefail
build=$1 out=$2
rm -rf "$out"
mkdir -p "$out"
cp "$build/dornix-jukebox.exe" THIRD-PARTY.txt "$out/"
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
du -sh "$out"

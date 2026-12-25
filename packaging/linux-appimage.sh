#!/bin/bash
# Packs the program with its libraries into one file for any Linux: linux-appimage.sh <build folder> <output file>
# Build it on the oldest supported system: the file works on that one and on all newer.
# Needs patchelf, squashfs-tools and wget.
set -euo pipefail
build=$1 out=$2
runtime=https://github.com/AppImage/type2-runtime/releases/download/20251108/runtime-x86_64
runtime_sum=2fca8b443c92510f1483a883f60061ad09b46b978b2631c807cd873a47ec260d
libraries=/usr/lib/$(dpkg-architecture -qDEB_HOST_MULTIARCH)
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
app=$work/app
mkdir -p "$app"/usr/{bin,lib,plugins,share/doc/dornix-jukebox}

strip -o "$app/usr/bin/dornix-jukebox" "$build/dornix-jukebox"
for kind in platforms imageformats xcbglintegrations platforminputcontexts platformthemes \
  wayland-shell-integration wayland-graphics-integration-client wayland-decoration-client; do
  [ ! -d "$libraries/qt6/plugins/$kind" ] || cp -r "$libraries/qt6/plugins/$kind" "$app/usr/plugins/"
done
# Screens without a desktop, and a theme that would pull in the whole of GTK.
rm -f "$app"/usr/plugins/platforms/libq{eglfs,linuxfb,minimalegl,vnc,vkkhrdisplay}* "$app"/usr/plugins/platformthemes/libqgtk3.so

# These stay with the system: they belong to its kernel, graphics driver, screen or sound.
system='^(ld-linux.*|libc|libm|libdl|libpthread|librt|libresolv|libgcc_s|libstdc\+\+|libGL|libEGL|libGLX|libGLdispatch|libOpenGL'
system+='|libvulkan|libX11|libX11-xcb|libxcb|libwayland-client|libasound|libfontconfig|libfreetype|libharfbuzz|libfribidi|libexpat|libz)\.so'
# ldd lists the libraries of the libraries too.
find "$app" -type f \( -name '*.so' -o -name dornix-jukebox \) -exec ldd {} + | awk '$3 ~ /^\// { print $3 }' | sort -u |
  while read -r file; do
    [[ $(basename "$file") =~ $system ]] || cp -L "$file" "$app/usr/lib/"
  done
for file in "$app"/usr/lib/*; do patchelf --set-rpath '$ORIGIN' "$file"; done
find "$app/usr/plugins" -name '*.so' -exec patchelf --set-rpath '$ORIGIN/../../lib' {} \;
patchelf --set-rpath '$ORIGIN/../lib' "$app/usr/bin/dornix-jukebox"
printf '[Paths]\nPrefix=..\nPlugins=plugins\n' > "$app/usr/bin/qt.conf"

cat > "$app/AppRun" <<'RUN'
#!/bin/sh
# Plugins of the system's own Qt do not fit the one in here.
unset QT_PLUGIN_PATH QT_QPA_PLATFORM_PLUGIN_PATH
exec "$(dirname "$(readlink -f "$0")")/usr/bin/dornix-jukebox" "$@"
RUN
chmod 755 "$app/AppRun"
cp packaging/dornix-jukebox.desktop "$app/"
cp assets/icon/icon-256.png "$app/dornix-jukebox.png"
ln -s dornix-jukebox.png "$app/.DirIcon"
cp LICENSE THIRD-PARTY.txt "$app/usr/share/doc/dornix-jukebox/"
cp assets/fonts/LICENSES.txt "$app/usr/share/doc/dornix-jukebox/fonts-licenses.txt"
# Which libraries these are, and from which source packages they were built.
{ . /etc/os-release; echo "Libraries from $PRETTY_NAME. Sources: apt-get source <name>, or https://snapshot.debian.org"; echo
  for file in "$app"/usr/lib/*; do
    name=$(basename "$file")
    dpkg -S "$libraries/$name" "/lib/${libraries##*/}/$name" "*/$name" 2> /dev/null | head -1 | cut -d: -f1 || true
  done | sort -u | xargs dpkg-query -W -f '${source:Package} ${source:Version}\n' | sort -u
} > "$app/usr/share/doc/dornix-jukebox/LIBRARIES.txt"

wget -q -O "$work/runtime" "$runtime"
echo "$runtime_sum  $work/runtime" | sha256sum -c --quiet
mksquashfs "$app" "$work/files" -root-owned -noappend -comp zstd -Xcompression-level 19 -quiet -no-progress
cat "$work/runtime" "$work/files" > "$out"
chmod 755 "$out"
ls -lh "$out"

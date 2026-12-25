#!/bin/bash
# Installs Dornix Jukebox on Debian, Ubuntu and their relatives. The command is in README.md.
# Takes the ready package when there is one for this system, otherwise builds it here.
set -euo pipefail

# Only the tools of the system take part. A compiler or a Python of the user's own, found first in
# PATH, or variables left for another project would spoil the build.
for name in $(compgen -e); do
  case $name in
    HOME | USER | LOGNAME | TERM | LANG | LC_* | LANGUAGE | DISPLAY | WAYLAND_DISPLAY | XAUTHORITY | \
    XDG_RUNTIME_DIR | SUDO_ASKPASS | DEBIAN_FRONTEND | *_proxy | *_PROXY) ;;
    *) unset "$name" 2> /dev/null || true ;;
  esac
done
export PATH=/usr/sbin:/usr/bin:/sbin:/bin
hash -r

home=https://github.com/mapletale/dj
. /etc/os-release
system=${ID:-unknown}${VERSION_ID:-}

say() { printf '\n\033[1m%s\033[0m\n' "$*"; }

if ! command -v apt-get > /dev/null || ! command -v dpkg > /dev/null; then
  say "Здесь нет apt. Как собрать программу на других системах, написано в $home#readme"
  exit 1
fi

# Debian gives sudo only to those who left the password of root empty during its installation.
as_root() {
  if [ "$(id -u)" = 0 ]; then
    bash -c "$1"
  elif command -v sudo > /dev/null && sudo -v; then
    sudo bash -c "$1"
  else
    say "Введите пароль администратора (root)"
    su - root -c "$1"
  fi
}

work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
chmod 755 "$work"   # apt reads the package as a user of its own
package=$work/dornix-jukebox.deb

if [ "$(dpkg --print-architecture)" = amd64 ] &&
   wget -q -O "$package" "$home/releases/latest/download/dornix-jukebox-$system.deb"; then
  say "Устанавливаю готовый пакет для ${PRETTY_NAME:-$system}"
  as_root "apt-get update; apt-get install -y --reinstall '$package'"
else
  say "Готового пакета для ${PRETTY_NAME:-$system} нет, собираю на месте. Это займёт несколько минут"
  as_root "apt-get update; apt-get install -y --no-install-recommends ca-certificates wget \
    g++ cmake ninja-build pkg-config dpkg-dev file qt6-base-dev libqt6opengl6-dev \
    qt6-image-formats-plugins qt6-wayland libmpv-dev libavformat-dev libavcodec-dev"
  mkdir "$work/source"
  wget -nv -O "$work/source.tar.gz" "$home/archive/HEAD.tar.gz"
  tar -xzf "$work/source.tar.gz" -C "$work/source" --strip-components=1
  cd "$work/source"
  # The same for libraries: what the user has put into /usr/local is not for this package.
  libraries=/usr/lib/$(dpkg-architecture -qDEB_HOST_MULTIARCH)
  export PKG_CONFIG_LIBDIR=$libraries/pkgconfig:/usr/lib/pkgconfig:/usr/share/pkgconfig
  mkdir "$work/headers"   # the compiler would look into /usr/local/include first
  for name in libavformat libavcodec libavutil mpv; do
    for place in "/usr/include/${libraries##*/}" /usr/include; do
      [ ! -d "$place/$name" ] || { ln -s "$place/$name" "$work/headers/$name"; break; }
    done
  done
  cmake --preset release -DCMAKE_SKIP_INSTALL_ALL_DEPENDENCY=ON -DCMAKE_IGNORE_PREFIX_PATH=/usr/local \
    -DCMAKE_C_COMPILER=/usr/bin/gcc -DCMAKE_CXX_COMPILER=/usr/bin/g++ \
    -DCMAKE_CXX_FLAGS="-isystem $work/headers"
  cmake --build --preset release --target dornix-jukebox
  (cd build/release && cpack)
  mv build/release/dornix-jukebox_*.deb "$package"
  as_root "apt-get install -y --reinstall '$package'"
  cd /
fi

say "Готово. Откройте «Dornix Jukebox» в меню программ или наберите dornix-jukebox. Выход: Ctrl+Q"

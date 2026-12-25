#!/bin/bash
# Fills the home of the user with what may be found on the computer of a programmer: tools that
# do not work and variables that point nowhere. The installation must not notice any of it.
set -euo pipefail
mkdir -p ~/.local/bin
for tool in cc c++ gcc g++ ld ar cmake cpack ninja make pkg-config pkgconf python3 perl tar file dpkg-shlibdeps; do
  printf '#!/bin/sh\necho "the broken %s of the user was started" >&2\nexit 1\n' $tool > ~/.local/bin/$tool
  chmod +x ~/.local/bin/$tool
done
cat > ~/.broken <<'END'
export PATH="$HOME/.local/bin:$PATH"
export CC="$HOME/.local/bin/cc" CXX="$HOME/.local/bin/c++" CFLAGS=-nonsense CXXFLAGS=-nonsense LDFLAGS=-nonsense
export CPATH=/nowhere LIBRARY_PATH=/nowhere LD_LIBRARY_PATH=/nowhere PKG_CONFIG_PATH=/nowhere PKG_CONFIG_LIBDIR=/nowhere
export CMAKE_GENERATOR=Nonsense CMAKE_PREFIX_PATH=/nowhere CMAKE_TOOLCHAIN_FILE=/nowhere/file.cmake
export PYTHONHOME=/nowhere PERL5LIB=/nowhere QT_PLUGIN_PATH=/nowhere TAR_OPTIONS=--nonsense DESTDIR=/nowhere
END
for header in libavformat/avformat.h libavcodec/avcodec.h mpv/client.h; do
  sudo mkdir -p "/usr/local/include/${header%/*}"
  echo '#error a header of another version' | sudo tee "/usr/local/include/$header" > /dev/null
done

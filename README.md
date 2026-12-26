# Dornix Jukebox

A fifties jukebox for the music you own. It fills the whole screen and has a single button. Windows, Linux and macOS, written in C++20 with Qt 6 and libmpv.

![Records on the shelf](docs/shelf-en.jpg)
![A record is playing](docs/playing-en.jpg)

## Install

The **[download page](https://mapletale.github.io/dj/)** picks the right file for your system. The same files are on the [Releases](https://github.com/mapletale/dj/releases) page:

| System | File |
| --- | --- |
| Windows 10 and 11 | `dornix-jukebox-windows.exe`, an installer, no administrator rights needed |
| Mac with Apple silicon, macOS 15 or later | `dornix-jukebox-macos-arm64.dmg`, drag the program to Applications |
| Debian 12 and 13, Ubuntu 24.04 and 26.04 | `dornix-jukebox-<system>.deb` |
| Other Linux on x86-64 | `dornix-jukebox-linux-x86_64.AppImage`, allow it to run in its properties and open it |

The program has no paid publisher signature. The first time you open it, Windows shows a blue window ("More info", then "Run anyway"), and macOS asks for permission in System Settings, Privacy & Security ("Open Anyway").

On Debian 12 and 13, Ubuntu 24.04 and 26.04 one command in the terminal does it too:

```sh
bash -c "$(wget -nv -O- https://raw.githubusercontent.com/mapletale/dj/HEAD/install.sh)"
```

It takes the ready package for your system from [Releases](https://github.com/mapletale/dj/releases). If there is none, it installs the libraries it needs and builds the program on the spot in a few minutes. Run it again to update.

To start: "Dornix Jukebox" in the menu of programs, or `dj` (the full name `dornix-jukebox` works too) in the terminal. To leave: `Ctrl+Q`. To remove: `sudo apt remove dornix-jukebox`.

## Controls

| What | How |
| --- | --- |
| Flip through the records | mouse wheel, arrow keys, dragging, the scale at the bottom |
| Find an artist | start typing the name, in any keyboard layout |
| Play a record | click it or press Enter |
| Stop and go back | the Stop button or Esc |
| Another song | click it in the list or right on the groove of the record, ← → |
| Seek | click the scale |
| Pause | space, or click the label of the record |
| Volume | ↑ ↓, and the wheel while a record plays |
| Settings | the lock at the bottom right, or F2 |
| Refresh the shelf | the button in the settings, or F5 |
| Leave | Ctrl+Q, on a Mac ⌘Q |

The jukebox speaks English or Russian, whichever fits your system.

## Music

A folder with files becomes a record, and single files in the main folder become 45s. Album images with a CUE sheet are split into songs. The cover comes from a picture in the folder or from the file itself, and without one the jukebox draws a sleeve of its own. New music appears by itself within seconds, and on network drives every 15 minutes or when you press F5.

**[How to arrange your music in folders](docs/music.md)**, so that names, the order of songs and covers come out right.

Formats: FLAC, ALAC, APE, WavPack, TTA, TAK, WAV, AIFF, DSD (DSF, DFF), Shorten, WMA Lossless, MP3, AAC/M4A, Ogg Vorbis, Opus, WMA, Musepack, AC3, DTS, TrueHD, Speex and everything else FFmpeg can read. Files with copy protection (DRM) do not play.

The songs of a record follow each other without gaps or clicks. Sound is opened at the native sample rate of the file.

### Straight to the DAC

Put a file named `mpv.conf` into the folder of the program, and the sound engine will read it. For example:

```
audio-exclusive=yes
```

The folder of the program is `~/.local/share/Dornix Jukebox Qt` on Linux, `%APPDATA%\Dornix Jukebox Qt` on Windows and `~/Library/Application Support/Dornix Jukebox Qt` on a Mac. It is better to turn off the mechanical sounds in the settings then, because the music holds the device. The same folder has `settings.json`, the catalogue, the covers and the log `jukebox.log`.

## Build and run

### Linux

Debian 12 and 13, Ubuntu 24.04 and 26.04:

```sh
sudo apt install build-essential gdb cmake ninja-build pkg-config \
  qt6-base-dev libqt6opengl6-dev qt6-image-formats-plugins qt6-wayland \
  libmpv-dev libavformat-dev libavcodec-dev
```

Fedora: `sudo dnf install gcc-c++ gdb cmake ninja-build pkgconf qt6-qtbase-devel qt6-qtimageformats qt6-qtwayland mpv-devel ffmpeg-devel` (`ffmpeg-devel` and the full set of codecs are in RPM Fusion).

Arch: `sudo pacman -S --needed base-devel gdb cmake ninja qt6-base qt6-imageformats qt6-wayland mpv ffmpeg`.

### Windows

1. Install [MSYS2](https://www.msys2.org) into `C:\msys64`.
2. Open "MSYS2 UCRT64" and run:

   ```sh
   pacman -S --needed mingw-w64-ucrt-x86_64-{gcc,gdb,cmake,ninja,pkgconf,qt6-base,qt6-imageformats,mpv,ffmpeg}
   ```

3. Add `C:\msys64\ucrt64\bin` to the beginning of the `Path` environment variable and restart VS Code.

### macOS

```sh
xcode-select --install
brew install cmake ninja pkgconf qt mpv ffmpeg
```

### Then the same everywhere

**In VS Code.** Open the folder of the project and agree to install the recommended extensions (CMake Tools and C/C++). At the bottom choose the preset "Debug" and the target `dornix-jukebox`. Build: `Ctrl+Shift+B`. Run under the debugger: `F5`, and the jukebox opens in an ordinary window.

**In the terminal.**

```sh
cmake --preset release
cmake --build --preset release
./build/release/dornix-jukebox      # on a Mac: open "build/release/Dornix Jukebox.app"
```

A package for Debian and Ubuntu: `cd build/release && cpack`, then `sudo apt install ./dornix-jukebox_*.deb`. It fits only the release of the system it was built on, because each has its own version of FFmpeg. The name of the file says which one.

The automatic build installs the package for each of the four releases on a clean system, starts it and plays a record. Mint 22 is based on Ubuntu 24.04 and should take its package, but this has not been tried on Mint itself. There is no package for Debian 11 and older.

### A new release

1. Change the version in `CMakeLists.txt`. The installer and the tag take it from there.
2. On the Actions tab open "Build", press Run workflow and tick "Publish a release". Or create a tag with this version, such as `v2.0.1`.

The build installs and starts every package on a clean system, and only then puts them on the Releases page. The names of the files do not depend on the version, so the links on the download page stay the same. The file for the Mac may appear later than the others.

The download page is `docs/index.html`. GitHub Pages shows it: Settings, Pages, Deploy from a branch, folder `/docs`.

## How it works

One program plays three parts, each in a process of its own.

- **The jukebox**: the window, the animation and the sound. libmpv reads and plays the music in its own threads, so the picture cannot make the sound stutter. The mechanical sounds are synthesised and take a separate path.
- **The librarian** (`--librarian`, two processes): reads tags and covers. A damaged file can only bring down the librarian, which then starts again and goes around that file. Later it tries the file once more, because a sleeping drive may have been to blame.
- **The guard** (`--guard`): if the jukebox crashes or freezes for half a minute, it starts it again, and the record goes on from the same place. If you close the window on purpose, the guard leaves with it.

| Folder | What is inside |
| --- | --- |
| `src/audio` | the player (`player`) and the mechanical sounds (`sounds`) |
| `src/library` | from folders to records: tags, CUE sheets, covers, the librarian |
| `src/system` | settings, log, guard, media keys, keeping the computer awake |
| `src/ui` | the jukebox: `machine` is in charge, the other files draw their parts |
| `tests` | checks that need no screen and no speakers |

Everything is drawn by code for the exact size of the screen, no picture is stretched. The graphics card does the drawing, or the processor when there is no card or its driver is faulty.

## Tests

`ctest --preset debug`, or `Ctrl+Shift+P` and "Run Test Task". `machine-test` drives the real jukebox with mouse and keys on screens of many shapes. To see what it sees:

```sh
JUKEBOX_PICTURES=/tmp/pictures JUKEBOX_SIZES=all ./build/debug/machine-test
```

Variables for debugging: `JUKEBOX_SIZE=1280x720` opens an ordinary window, `JUKEBOX_VERBOSE=1` prints the log to the terminal, `JUKEBOX_RENDER=raster` or `gl` chooses how to draw, `JUKEBOX_HOME=/path` gives a separate folder for the settings.

The program does not go online and sends nothing anywhere.

## Licence

GNU General Public License, version 3 or any later one, see `LICENSE`. Third-party components and their licences are listed in `THIRD-PARTY.txt`. The libraries inside the ready packages, with the addresses of their sources, are listed in `LIBRARIES.txt` beside the program.

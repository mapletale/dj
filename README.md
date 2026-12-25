# Dornix Jukebox

Музыкальный автомат в духе пятидесятых для вашей собственной музыки. На весь экран, с одной кнопкой. Windows, Linux и macOS, C++20, Qt 6 и libmpv.

![Полка с пластинками](docs/shelf.jpg)
![Пластинка играет](docs/playing.jpg)

## Установить

Debian 12 и 13, Ubuntu 24.04 и 26.04, одна команда в терминале. Она сама выберет пакет для вашей системы:

```sh
sudo apt update; . /etc/os-release; wget -O /tmp/dornix-jukebox.deb "https://github.com/mapletale/dj/releases/latest/download/dornix-jukebox-$ID$VERSION_ID.deb" && sudo apt install -y /tmp/dornix-jukebox.deb
```

Запуск: «Dornix Jukebox» в меню программ или `dornix-jukebox` в терминале. Выход: `Ctrl+Q`. Удаление: `sudo apt remove dornix-jukebox`.

Программы для Windows и macOS лежат на странице [Releases](https://github.com/mapletale/dj/releases/latest).

## Собрать и запустить

### Linux

Debian 12 и 13, Ubuntu 24.04 и 26.04:

```sh
sudo apt install build-essential gdb cmake ninja-build pkg-config \
  qt6-base-dev libqt6opengl6-dev qt6-image-formats-plugins qt6-wayland \
  libmpv-dev libavformat-dev libavcodec-dev
```

Fedora: `sudo dnf install gcc-c++ gdb cmake ninja-build pkgconf qt6-qtbase-devel qt6-qtimageformats qt6-qtwayland mpv-devel ffmpeg-devel` (`ffmpeg-devel` и полный набор кодеков лежат в RPM Fusion).

Arch: `sudo pacman -S --needed base-devel gdb cmake ninja qt6-base qt6-imageformats qt6-wayland mpv ffmpeg`.

### Windows

1. Установите [MSYS2](https://www.msys2.org) в папку `C:\msys64`.
2. Откройте «MSYS2 UCRT64» и выполните:

   ```sh
   pacman -S --needed mingw-w64-ucrt-x86_64-{gcc,gdb,cmake,ninja,pkgconf,qt6-base,qt6-imageformats,mpv,ffmpeg}
   ```

3. Добавьте `C:\msys64\ucrt64\bin` в начало переменной среды `Path` и перезапустите VS Code.

### macOS

```sh
xcode-select --install
brew install cmake ninja pkgconf qt mpv ffmpeg
```

### Дальше одинаково

**В VS Code.** Откройте папку проекта и согласитесь установить рекомендованные расширения (CMake Tools и C/C++). Внизу выберите набор «Отладка» и цель `dornix-jukebox`. Сборка: `Ctrl+Shift+B`. Запуск под отладчиком: `F5`, автомат откроется в обычном окне.

**В терминале.**

```sh
cmake --preset release
cmake --build --preset release
./build/release/dornix-jukebox      # на Mac: open "build/release/Dornix Jukebox.app"
```

Пакет для Debian и Ubuntu: `cd build/release && cpack`, затем `sudo apt install ./dornix-jukebox_*.deb`. Пакет подходит только к тому выпуску системы, на котором собран, потому что в каждом своя версия FFmpeg. Выпуск указан в имени файла.

Готовый пакет для каждого из четырёх выпусков при автосборке ставится на чистую систему, запускается и играет пластинку. Mint 22 основан на Ubuntu 24.04, и ему должен подойти её пакет, но на самом Mint это не проверялось. Для Debian 11 и старше пакета нет.

Новый выпуск: поменяйте версию в `CMakeLists.txt` и отправьте метку, например `git tag v2.0.1 && git push origin v2.0.1`. Сборка сама проверит пакеты и положит их в Releases. У программы нет платной подписи издателя, поэтому при первом запуске Windows покажет синее окно («Подробнее», «Выполнить в любом случае»), а macOS попросит разрешение в «Системных настройках», раздел «Конфиденциальность и безопасность».

## Управление

| Что сделать | Как |
| --- | --- |
| Листать пластинки | колесо мыши, стрелки, перетаскивание, шкала внизу |
| Найти исполнителя | начните печатать имя, раскладка не важна |
| Поставить пластинку | щёлкнуть по ней или Enter |
| Остановить и вернуться | кнопка «Стоп» или Esc |
| Другая песня | щёлкнуть по списку или прямо по дорожке на пластинке, ← → |
| Перемотать | щёлкнуть по шкале |
| Пауза | пробел или щелчок по этикетке |
| Громкость | ↑ ↓, во время игры ещё и колесо |
| Настройки | замок справа внизу или F2 |
| Выйти | Ctrl+Q, на Mac ⌘Q |

## Музыка

Одна папка с файлами становится одной пластинкой, отдельные файлы в корне становятся синглами на 45 оборотов. Образы альбомов с CUE делятся на песни. Обложка берётся из картинки в папке или из самого файла, а если её нет, автомат рисует конверт сам. Новую музыку программа находит сама, перезапускать её не нужно.

Форматы: FLAC, ALAC, APE, WavPack, TTA, TAK, WAV, AIFF, DSD (DSF, DFF), Shorten, WMA Lossless, MP3, AAC/M4A, Ogg Vorbis, Opus, WMA, Musepack, AC3, DTS, TrueHD, Speex и всё остальное, что умеет FFmpeg. Файлы с защитой от копирования (DRM) не играют.

Песни одной пластинки идут без пауз и щелчков между ними. Звук открывается в родной частоте файла.

### Прямой вывод на ЦАП

Положите файл `mpv.conf` в папку программы, и его прочитает звуковой движок. Например:

```
audio-exclusive=yes
```

Папка программы: `~/.local/share/Dornix Jukebox Qt` в Linux, `%APPDATA%\Dornix Jukebox Qt` в Windows, `~/Library/Application Support/Dornix Jukebox Qt` на Mac. Звуки механизма при этом лучше выключить в настройках, потому что устройство занято музыкой. Там же лежат `settings.json`, каталог, обложки и журнал `jukebox.log`.

## Как это устроено

Одна программа играет три роли, каждая в своём процессе.

- **Автомат**: окно, анимация и звук. Музыку читает и играет libmpv в собственных потоках, поэтому картинка не может заставить звук заикаться. Звуки механизма синтезируются и идут отдельно.
- **Библиотекарь** (`--librarian`, два процесса): читает теги и обложки. Битый файл может уронить только его, тогда он запускается снова и обходит этот файл.
- **Сторож** (`--guard`): если автомат упал или завис на полминуты, запускает его снова, и пластинка продолжает с того же места. Если окно закрыли нарочно, сторож уходит вместе с ним.

| Папка | Что внутри |
| --- | --- |
| `src/audio` | проигрыватель (`player`) и звуки механизма (`sounds`) |
| `src/library` | из папок в пластинки: теги, CUE, обложки, библиотекарь |
| `src/system` | настройки, журнал, сторож, медиаклавиши и запрет сна |
| `src/ui` | автомат: `machine` управляет, остальные файлы рисуют свои части |
| `tests` | проверки без экрана и колонок |

Всё нарисовано кодом под точный размер экрана, растянутых картинок нет. Рисует видеокарта, а если её нет или драйвер неисправен, то процессор.

## Проверки

`ctest --preset debug` или `Ctrl+Shift+P`, «Run Test Task». `machine-test` управляет настоящим автоматом мышью и клавишами на экранах разной формы. Посмотреть, что он видит:

```sh
JUKEBOX_PICTURES=/tmp/pictures JUKEBOX_SIZES=all ./build/debug/machine-test
```

Переменные для отладки: `JUKEBOX_SIZE=1280x720` открывает обычное окно, `JUKEBOX_VERBOSE=1` выводит журнал в терминал, `JUKEBOX_RENDER=raster` или `gl` выбирает способ рисования, `JUKEBOX_HOME=/путь` даёт отдельную папку настроек.

Программа не выходит в интернет и ничего никуда не отправляет. Чужие компоненты и их лицензии перечислены в `THIRD-PARTY.txt`.

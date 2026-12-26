cmake_minimum_required(VERSION 3.22)
project(DornixJukebox VERSION 2.0.0 LANGUAGES C CXX)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE RelWithDebInfo CACHE STRING "" FORCE)
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)

find_package(Qt6 6.4 REQUIRED COMPONENTS Core Gui Widgets OpenGL Network Test)
find_package(PkgConfig REQUIRED)
pkg_check_modules(FFMPEG REQUIRED IMPORTED_TARGET libavformat libavcodec libavutil)
if(APPLE)
  # Homebrew's description of mpv leads to packages that pkg-config cannot see. The library
  # itself is all we need.
  find_program(BREW brew HINTS /opt/homebrew/bin /usr/local/bin)
  if(BREW)
    execute_process(COMMAND ${BREW} --prefix OUTPUT_VARIABLE BREW_PREFIX OUTPUT_STRIP_TRAILING_WHITESPACE)
  endif()
  find_library(MPV_LIBRARY mpv HINTS "${BREW_PREFIX}/lib" REQUIRED)
  find_path(MPV_INCLUDE mpv/client.h HINTS "${BREW_PREFIX}/include" REQUIRED)
  add_library(PkgConfig::MPV INTERFACE IMPORTED)
  target_link_libraries(PkgConfig::MPV INTERFACE "${MPV_LIBRARY}")
  target_include_directories(PkgConfig::MPV INTERFACE "${MPV_INCLUDE}")
else()
  pkg_check_modules(MPV REQUIRED IMPORTED_TARGET mpv)
endif()
if(MINGW)
  # MSYS2 describes some packages with paths that only its own shell understands. The compiler
  # looks into the same folder anyway.
  foreach(target PkgConfig::MPV PkgConfig::FFMPEG)
    get_target_property(dirs ${target} INTERFACE_INCLUDE_DIRECTORIES)
    set(real "")
    foreach(dir IN LISTS dirs)
      if(dir AND EXISTS "${dir}")
        list(APPEND real "${dir}")
      endif()
    endforeach()
    set_target_properties(${target} PROPERTIES INTERFACE_INCLUDE_DIRECTORIES "${real}")
  endforeach()
endif()
find_package(Threads REQUIRED)

# miniaudio is one large C file. It lives apart, so that our own warnings stay readable.
add_library(miniaudio STATIC src/audio/miniaudio.c third_party/miniaudio.h)
target_include_directories(miniaudio SYSTEM PUBLIC third_party)
target_link_libraries(miniaudio PUBLIC Threads::Threads ${CMAKE_DL_LIBS})
if(UNIX AND NOT APPLE)
  target_link_libraries(miniaudio PUBLIC m)
endif()

add_library(jukebox-core STATIC
  src/app.cpp src/app.h
  src/audio/player.cpp src/audio/player.h
  src/audio/sounds.cpp src/audio/sounds.h
  src/library/album.cpp src/library/album.h
  src/library/cue.cpp src/library/cue.h
  src/library/folderwatch.cpp src/library/folderwatch.h
  src/library/librarian.cpp src/library/librarian.h
  src/library/librarianclient.cpp src/library/librarianclient.h
  src/library/media.cpp src/library/media.h
  src/library/paths.cpp src/library/paths.h
  src/library/shelver.cpp src/library/shelver.h
  src/library/text.cpp src/library/text.h
  src/system/desktop.cpp src/system/desktop.h
  src/system/guard.cpp src/system/guard.h
  src/system/log.cpp src/system/log.h
  src/system/settings.cpp src/system/settings.h
  src/ui/art.cpp src/ui/art.h
  src/ui/bubbles.cpp src/ui/bubbles.h
  src/ui/cabinet.cpp src/ui/cabinet.h
  src/ui/canvas.cpp src/ui/canvas.h
  src/ui/dial.cpp src/ui/dial.h
  src/ui/layout.cpp src/ui/layout.h
  src/ui/machine.cpp src/ui/machine.h
  src/ui/plate.cpp src/ui/plate.h
  src/ui/rack.cpp src/ui/rack.h
  src/ui/servicepanel.cpp src/ui/servicepanel.h
  src/ui/trackcard.cpp src/ui/trackcard.h
  src/ui/window.cpp src/ui/window.h
  src/ui/words.cpp src/ui/words.h
)
target_include_directories(jukebox-core PUBLIC src)
target_compile_definitions(jukebox-core PRIVATE JUKEBOX_VERSION="${PROJECT_VERSION}")
target_link_libraries(jukebox-core PUBLIC Qt6::Widgets Qt6::OpenGL Qt6::Network PRIVATE miniaudio PkgConfig::MPV PkgConfig::FFMPEG)
if(APPLE)
  target_link_libraries(jukebox-core PRIVATE "-framework IOKit" "-framework CoreFoundation" "-framework CoreServices")
elseif(UNIX)
  find_package(Qt6 REQUIRED COMPONENTS DBus)
  target_link_libraries(jukebox-core PRIVATE Qt6::DBus)
endif()
if(NOT MSVC)
  target_compile_options(jukebox-core PRIVATE -Wall -Wextra -Wpedantic -Wno-missing-field-initializers)
endif()

add_executable(dornix-jukebox src/main.cpp assets/assets.qrc)
target_link_libraries(dornix-jukebox PRIVATE jukebox-core)
if(WIN32)
  configure_file(packaging/windows.rc.in windows.rc @ONLY)
  target_sources(dornix-jukebox PRIVATE "${CMAKE_BINARY_DIR}/windows.rc")
  set_target_properties(dornix-jukebox PROPERTIES WIN32_EXECUTABLE $<NOT:$<CONFIG:Debug>>)
elseif(APPLE)
  set_source_files_properties(assets/icon/icon.icns PROPERTIES MACOSX_PACKAGE_LOCATION Resources)
  target_sources(dornix-jukebox PRIVATE assets/icon/icon.icns)
  set_target_properties(dornix-jukebox PROPERTIES
    MACOSX_BUNDLE ON
    OUTPUT_NAME "Dornix Jukebox"
    MACOSX_BUNDLE_INFO_PLIST ${CMAKE_SOURCE_DIR}/packaging/Info.plist.in)
endif()

enable_testing()
add_executable(library-test tests/library_test.cpp)
target_link_libraries(library-test PRIVATE jukebox-core Qt6::Test)
add_test(NAME library COMMAND library-test)

add_executable(machine-test tests/machine_test.cpp assets/assets.qrc)
target_link_libraries(machine-test PRIVATE jukebox-core Qt6::Test)
add_test(NAME machine COMMAND machine-test -o machine-test.txt,txt -o -,txt)
set_tests_properties(machine PROPERTIES TIMEOUT 900)

if(UNIX AND NOT APPLE)
  set(CMAKE_INSTALL_DOCDIR share/doc/dornix-jukebox)
  include(GNUInstallDirs)
  install(TARGETS dornix-jukebox RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
  # The short name for the terminal.
  file(CREATE_LINK dornix-jukebox "${CMAKE_BINARY_DIR}/dj" SYMBOLIC)
  install(FILES "${CMAKE_BINARY_DIR}/dj" DESTINATION ${CMAKE_INSTALL_BINDIR})
  install(FILES packaging/dornix-jukebox.desktop DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)
  install(FILES assets/icon/icon-256.png DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/256x256/apps RENAME dornix-jukebox.png)
  install(FILES README.md LICENSE THIRD-PARTY.txt DESTINATION ${CMAKE_INSTALL_DOCDIR})
  install(FILES assets/fonts/LICENSES.txt DESTINATION ${CMAKE_INSTALL_DOCDIR} RENAME fonts-licenses.txt)

  set(CPACK_PACKAGE_NAME dornix-jukebox)
  set(CPACK_PACKAGE_CONTACT "Dornix")
  set(CPACK_PACKAGE_DESCRIPTION_SUMMARY "A retro jukebox for your own music")
  # The names of the FFmpeg packages differ from release to release, so a package fits only the
  # system it was built on. Its name says which one that is.
  cmake_host_system_information(RESULT SYSTEM QUERY DISTRIB_ID DISTRIB_VERSION_ID)
  list(JOIN SYSTEM "" SYSTEM)
  set(CPACK_DEBIAN_PACKAGE_RELEASE "${SYSTEM}")
  set(CPACK_GENERATOR DEB)
  set(CPACK_DEBIAN_PACKAGE_SHLIBDEPS ON)
  set(CPACK_DEBIAN_PACKAGE_DEPENDS "qt6-image-formats-plugins, qt6-wayland")
  set(CPACK_DEBIAN_PACKAGE_SECTION sound)
  set(CPACK_DEBIAN_FILE_NAME DEB-DEFAULT)
  set(CPACK_STRIP_FILES ON)
  include(CPack)
endif()

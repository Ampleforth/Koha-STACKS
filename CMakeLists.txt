cmake_minimum_required(VERSION 3.21)
project(tagmagic VERSION 0.8.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

find_package(Qt6 REQUIRED COMPONENTS Core Gui Widgets Network Qml Quick QuickControls2 Svg Test)

# src/app: the window, settings and sounds; src/reader: FEIG readers and tag
# data; src/retagger: converting tags; src/inventory: Koha reports and shelf
# checks; src/inspector: describing everything read from a tag; src/writer:
# writing barcodes to new tags. Everything but main.cpp goes into one library
# shared by the app and the tests, so each source compiles once and a new file
# needs no line here.
set(source_dirs app reader retagger inventory inspector writer)
set(core_sources)
foreach(dir IN LISTS source_dirs)
  file(GLOB dir_sources CONFIGURE_DEPENDS src/${dir}/*.cpp src/${dir}/*.h)
  list(APPEND core_sources ${dir_sources})
endforeach()
list(REMOVE_ITEM core_sources ${CMAKE_SOURCE_DIR}/src/app/main.cpp)
add_library(tagmagic_core STATIC ${core_sources})
list(TRANSFORM source_dirs PREPEND "${CMAKE_SOURCE_DIR}/src/" OUTPUT_VARIABLE include_dirs)
target_include_directories(tagmagic_core PUBLIC ${include_dirs})
target_compile_definitions(tagmagic_core PUBLIC TAGMAGIC_VERSION="${PROJECT_VERSION}")
target_link_libraries(tagmagic_core PUBLIC
  Qt6::Core Qt6::Gui Qt6::Widgets Qt6::Network Qt6::Qml Qt6::Quick Qt6::QuickControls2 Qt6::Svg)
if(WIN32)
  target_link_libraries(tagmagic_core PUBLIC winmm crypt32)
endif()
if(MSVC)
  target_compile_options(tagmagic_core PUBLIC /W4 /utf-8)
else()
  target_compile_options(tagmagic_core PUBLIC -Wall -Wextra)
endif()

qt_add_executable(tagmagic WIN32 src/app/main.cpp src/app/resources.qrc)
target_link_libraries(tagmagic PRIVATE tagmagic_core)
if(WIN32)
  enable_language(RC)
  # The version in the file's Properties comes from project() above.
  configure_file(share/tagmagic.rc.in "${CMAKE_CURRENT_BINARY_DIR}/tagmagic.rc" @ONLY)
  target_sources(tagmagic PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/tagmagic.rc")
  target_include_directories(tagmagic PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/share")
  set_target_properties(tagmagic PROPERTIES OUTPUT_NAME TagMagic)
endif()

# The tests load the real Main.qml, so they carry the resources too.
enable_testing()
add_executable(tagmagic_tests tests/tagmagic_tests.cpp src/app/resources.qrc)
target_link_libraries(tagmagic_tests PRIVATE tagmagic_core Qt6::Test)
add_test(NAME tagmagic_tests COMMAND tagmagic_tests)
set_tests_properties(tagmagic_tests PROPERTIES
  TIMEOUT 120
  ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_FORCE_STDERR_LOGGING=1;QT_QUICK_BACKEND=software;TAGMAGIC_MUTE=1;TAGMAGIC_TEST=1")

# `cmake --install build --prefix ~/.local` puts the Linux preview in the
# launcher; Windows uses the portable package from bin/package-windows.ps1.
include(GNUInstallDirs)
install(TARGETS tagmagic RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
set(icon_install_dir "${CMAKE_INSTALL_DATADIR}/icons/hicolor/256x256/apps")
install(FILES share/tagmagic.png DESTINATION "${icon_install_dir}")
string(CONFIGURE [=[
    set(TAGMAGIC_ICON_PATH "@icon_install_dir@/tagmagic.png")
    cmake_path(ABSOLUTE_PATH TAGMAGIC_ICON_PATH BASE_DIRECTORY "${CMAKE_INSTALL_PREFIX}" NORMALIZE)
    set(desktop_file "@CMAKE_INSTALL_DATADIR@/applications/tagmagic.desktop")
    cmake_path(ABSOLUTE_PATH desktop_file BASE_DIRECTORY "${CMAKE_INSTALL_PREFIX}" NORMALIZE)
    configure_file("@CMAKE_CURRENT_SOURCE_DIR@/share/tagmagic.desktop.in" "$ENV{DESTDIR}${desktop_file}" @ONLY)
]=] desktop_install_code @ONLY)
install(CODE "${desktop_install_code}")

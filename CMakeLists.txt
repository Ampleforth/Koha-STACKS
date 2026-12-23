cmake_minimum_required(VERSION 3.21)
project(stacks VERSION 1.3.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

find_package(Qt6 REQUIRED COMPONENTS Core Gui Widgets PrintSupport Network Qml Quick QuickControls2 Svg WebEngineQuick Test)

# src/app: the window, settings and sounds; src/reader: FEIG readers and tag
# data; src/retagger: converting tags; src/inventory: Koha reports and shelf
# checks; src/inspector: describing everything read from a tag; src/writer:
# writing barcodes to new tags; src/staffcirc: checking items in and out
# for Koha; src/labels: Spine Labels, printing labels; src/selfcheck: the
# Self Check kiosk (SIP2, receipts, events). Everything but main.cpp goes into one library
# shared by the app and the tests, so each source compiles once and a new file
# needs no line here.
set(source_dirs app reader retagger inventory inspector writer staffcirc labels selfcheck)
set(core_sources)
foreach(dir IN LISTS source_dirs)
  file(GLOB dir_sources CONFIGURE_DEPENDS src/${dir}/*.cpp src/${dir}/*.h)
  list(APPEND core_sources ${dir_sources})
endforeach()
list(REMOVE_ITEM core_sources ${CMAKE_SOURCE_DIR}/src/app/main.cpp)
add_library(stacks_core STATIC ${core_sources})
list(TRANSFORM source_dirs PREPEND "${CMAKE_SOURCE_DIR}/src/" OUTPUT_VARIABLE include_dirs)
target_include_directories(stacks_core PUBLIC ${include_dirs})
target_compile_definitions(stacks_core PUBLIC STACKS_VERSION="${PROJECT_VERSION}")
target_link_libraries(stacks_core PUBLIC
  Qt6::Core Qt6::Gui Qt6::Widgets Qt6::PrintSupport Qt6::Network Qt6::Qml Qt6::Quick Qt6::QuickControls2 Qt6::Svg
  Qt6::WebEngineQuick)
if(WIN32)
  target_link_libraries(stacks_core PUBLIC winmm Advapi32 Comdlg32 Gdi32 Ole32 Shell32 User32 Winspool)
endif()
if(MSVC)
  target_compile_options(stacks_core PUBLIC /W4 /utf-8)
else()
  target_compile_options(stacks_core PUBLIC -Wall -Wextra)
endif()

qt_add_executable(stacks WIN32 src/app/main.cpp src/app/resources.qrc src/app/style.qrc)
target_link_libraries(stacks PRIVATE stacks_core)
if(WIN32)
  enable_language(RC)
  # The version in the file's Properties comes from project() above.
  configure_file(share/stacks.rc.in "${CMAKE_CURRENT_BINARY_DIR}/stacks.rc" @ONLY)
  target_sources(stacks PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/stacks.rc")
  target_include_directories(stacks PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/share")
  set_target_properties(stacks PROPERTIES OUTPUT_NAME STACKS)
endif()

# The tests load the real Main.qml, so they carry the resources too.
enable_testing()
add_executable(stacks_tests tests/stacks_tests.cpp src/app/resources.qrc src/app/style.qrc)
target_link_libraries(stacks_tests PRIVATE stacks_core Qt6::Test)
add_test(NAME stacks_tests COMMAND stacks_tests)
set_tests_properties(stacks_tests PROPERTIES
  TIMEOUT 120
  ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_FORCE_STDERR_LOGGING=1;QT_QUICK_BACKEND=software;STACKS_MUTE=1;STACKS_TEST=1")

# Self Check's tests, with a fake Koha SIP2 server and mail server; the last
# loads the real window, so it carries the resources too.
add_executable(selfcheck_tests tests/selfcheck_tests.cpp src/app/resources.qrc src/app/style.qrc)
target_link_libraries(selfcheck_tests PRIVATE stacks_core Qt6::Test)
add_test(NAME selfcheck_tests COMMAND selfcheck_tests)
set_tests_properties(selfcheck_tests PROPERTIES
  TIMEOUT 120
  ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_FORCE_STDERR_LOGGING=1;QT_QUICK_BACKEND=software;STACKS_MUTE=1;STACKS_TEST=1")

# Spine Labels' own tests, from Chiroprinter.
add_executable(spinelabels_tests tests/spinelabels_tests.cpp)
target_link_libraries(spinelabels_tests PRIVATE stacks_core Qt6::Test)
add_test(NAME spinelabels_tests COMMAND spinelabels_tests)
set_tests_properties(spinelabels_tests PROPERTIES
  TIMEOUT 120
  ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_FORCE_STDERR_LOGGING=1;QT_QUICK_BACKEND=software;STACKS_MUTE=1;STACKS_TEST=1")

# `cmake --install build --prefix ~/.local` puts the Linux preview in the
# launcher; Windows uses the portable package from bin/package-windows.ps1.
include(GNUInstallDirs)
install(TARGETS stacks RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
set(icon_install_dir "${CMAKE_INSTALL_DATADIR}/icons/hicolor/256x256/apps")
install(FILES share/stacks.png DESTINATION "${icon_install_dir}")
string(CONFIGURE [=[
    set(STACKS_ICON_PATH "@icon_install_dir@/stacks.png")
    cmake_path(ABSOLUTE_PATH STACKS_ICON_PATH BASE_DIRECTORY "${CMAKE_INSTALL_PREFIX}" NORMALIZE)
    set(desktop_file "@CMAKE_INSTALL_DATADIR@/applications/stacks.desktop")
    cmake_path(ABSOLUTE_PATH desktop_file BASE_DIRECTORY "${CMAKE_INSTALL_PREFIX}" NORMALIZE)
    configure_file("@CMAKE_CURRENT_SOURCE_DIR@/share/stacks.desktop.in" "$ENV{DESTDIR}${desktop_file}" @ONLY)
]=] desktop_install_code @ONLY)
install(CODE "${desktop_install_code}")

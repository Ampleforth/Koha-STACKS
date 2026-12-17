cmake_minimum_required(VERSION 3.21)
project(retagger VERSION 0.2.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

find_package(Qt6 REQUIRED COMPONENTS Core Gui Widgets Network Qml Quick QuickControls2 Svg Test)

# Everything but main.cpp, shared by the app and the tests, so each source
# compiles once and a new file in src/ needs no line here.
file(GLOB retagger_sources CONFIGURE_DEPENDS src/*.cpp src/*.h)
list(REMOVE_ITEM retagger_sources ${CMAKE_SOURCE_DIR}/src/main.cpp)
add_library(retagger_core STATIC ${retagger_sources})
target_include_directories(retagger_core PUBLIC src)
target_compile_definitions(retagger_core PUBLIC RETAGGER_VERSION="${PROJECT_VERSION}")
target_link_libraries(retagger_core PUBLIC
  Qt6::Core Qt6::Gui Qt6::Widgets Qt6::Network Qt6::Qml Qt6::Quick Qt6::QuickControls2 Qt6::Svg)
if(WIN32)
  target_link_libraries(retagger_core PUBLIC winmm)
endif()
if(MSVC)
  target_compile_options(retagger_core PUBLIC /W4 /utf-8)
else()
  target_compile_options(retagger_core PUBLIC -Wall -Wextra)
endif()

qt_add_executable(retagger WIN32 src/main.cpp src/resources.qrc)
target_link_libraries(retagger PRIVATE retagger_core)
if(WIN32)
  enable_language(RC)
  target_sources(retagger PRIVATE share/retagger.rc)
  target_include_directories(retagger PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/share")
  set_target_properties(retagger PROPERTIES OUTPUT_NAME Retagger)
endif()

# The tests load the real Main.qml, so they carry the resources too.
enable_testing()
add_executable(retagger_tests tests/retagger_tests.cpp src/resources.qrc)
target_link_libraries(retagger_tests PRIVATE retagger_core Qt6::Test)
add_test(NAME retagger_tests COMMAND retagger_tests)
set_tests_properties(retagger_tests PROPERTIES
  TIMEOUT 90
  ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_FORCE_STDERR_LOGGING=1;QT_QUICK_BACKEND=software;RETAGGER_MUTE=1;RETAGGER_TEST=1")

# `cmake --install build --prefix ~/.local` puts the Linux preview in the
# launcher; Windows uses the portable package from bin/package-windows.ps1.
include(GNUInstallDirs)
install(TARGETS retagger RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
set(icon_install_dir "${CMAKE_INSTALL_DATADIR}/icons/hicolor/256x256/apps")
install(FILES share/retagger.png DESTINATION "${icon_install_dir}")
string(CONFIGURE [=[
    set(RETAGGER_ICON_PATH "@icon_install_dir@/retagger.png")
    cmake_path(ABSOLUTE_PATH RETAGGER_ICON_PATH BASE_DIRECTORY "${CMAKE_INSTALL_PREFIX}" NORMALIZE)
    set(desktop_file "@CMAKE_INSTALL_DATADIR@/applications/retagger.desktop")
    cmake_path(ABSOLUTE_PATH desktop_file BASE_DIRECTORY "${CMAKE_INSTALL_PREFIX}" NORMALIZE)
    configure_file("@CMAKE_CURRENT_SOURCE_DIR@/share/retagger.desktop.in" "$ENV{DESTDIR}${desktop_file}" @ONLY)
]=] desktop_install_code @ONLY)
install(CODE "${desktop_install_code}")

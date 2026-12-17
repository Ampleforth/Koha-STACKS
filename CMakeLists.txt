cmake_minimum_required(VERSION 3.21)
project(wanddex VERSION 0.3.0 LANGUAGES CXX)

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
# checks. Everything but main.cpp goes into one library shared by the app and
# the tests, so each source compiles once and a new file needs no line here.
set(source_dirs app reader retagger inventory)
set(core_sources)
foreach(dir IN LISTS source_dirs)
  file(GLOB dir_sources CONFIGURE_DEPENDS src/${dir}/*.cpp src/${dir}/*.h)
  list(APPEND core_sources ${dir_sources})
endforeach()
list(REMOVE_ITEM core_sources ${CMAKE_SOURCE_DIR}/src/app/main.cpp)
add_library(wanddex_core STATIC ${core_sources})
list(TRANSFORM source_dirs PREPEND "${CMAKE_SOURCE_DIR}/src/" OUTPUT_VARIABLE include_dirs)
target_include_directories(wanddex_core PUBLIC ${include_dirs})
target_compile_definitions(wanddex_core PUBLIC WANDDEX_VERSION="${PROJECT_VERSION}")
target_link_libraries(wanddex_core PUBLIC
  Qt6::Core Qt6::Gui Qt6::Widgets Qt6::Network Qt6::Qml Qt6::Quick Qt6::QuickControls2 Qt6::Svg)
if(WIN32)
  target_link_libraries(wanddex_core PUBLIC winmm crypt32)
endif()
if(MSVC)
  target_compile_options(wanddex_core PUBLIC /W4 /utf-8)
else()
  target_compile_options(wanddex_core PUBLIC -Wall -Wextra)
endif()

qt_add_executable(wanddex WIN32 src/app/main.cpp src/app/resources.qrc)
target_link_libraries(wanddex PRIVATE wanddex_core)
if(WIN32)
  enable_language(RC)
  target_sources(wanddex PRIVATE share/wanddex.rc)
  target_include_directories(wanddex PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/share")
  set_target_properties(wanddex PROPERTIES OUTPUT_NAME Wanddex)
endif()

# The tests load the real Main.qml, so they carry the resources too.
enable_testing()
add_executable(wanddex_tests tests/wanddex_tests.cpp src/app/resources.qrc)
target_link_libraries(wanddex_tests PRIVATE wanddex_core Qt6::Test)
add_test(NAME wanddex_tests COMMAND wanddex_tests)
set_tests_properties(wanddex_tests PROPERTIES
  TIMEOUT 120
  ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_FORCE_STDERR_LOGGING=1;QT_QUICK_BACKEND=software;WANDDEX_MUTE=1;WANDDEX_TEST=1")

# `cmake --install build --prefix ~/.local` puts the Linux preview in the
# launcher; Windows uses the portable package from bin/package-windows.ps1.
include(GNUInstallDirs)
install(TARGETS wanddex RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
set(icon_install_dir "${CMAKE_INSTALL_DATADIR}/icons/hicolor/256x256/apps")
install(FILES share/wanddex.png DESTINATION "${icon_install_dir}")
string(CONFIGURE [=[
    set(WANDDEX_ICON_PATH "@icon_install_dir@/wanddex.png")
    cmake_path(ABSOLUTE_PATH WANDDEX_ICON_PATH BASE_DIRECTORY "${CMAKE_INSTALL_PREFIX}" NORMALIZE)
    set(desktop_file "@CMAKE_INSTALL_DATADIR@/applications/wanddex.desktop")
    cmake_path(ABSOLUTE_PATH desktop_file BASE_DIRECTORY "${CMAKE_INSTALL_PREFIX}" NORMALIZE)
    configure_file("@CMAKE_CURRENT_SOURCE_DIR@/share/wanddex.desktop.in" "$ENV{DESTDIR}${desktop_file}" @ONLY)
]=] desktop_install_code @ONLY)
install(CODE "${desktop_install_code}")

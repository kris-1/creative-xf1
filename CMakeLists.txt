cmake_minimum_required(VERSION 3.21)
project(creative-xf1 VERSION 0.1.1 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

find_package(Qt6 REQUIRED COMPONENTS Core Gui Network Qml Quick QuickControls2 DBus Test QuickTest)

# Everything but main.cpp, shared by the app and the tests, so each source
# compiles once and a new file in src/ needs no line here.
file(GLOB creative-xf1_sources CONFIGURE_DEPENDS src/*.cpp src/*.h)
list(REMOVE_ITEM creative-xf1_sources ${CMAKE_SOURCE_DIR}/src/main.cpp)
add_library(creative-xf1_core STATIC ${creative-xf1_sources})
target_include_directories(creative-xf1_core PUBLIC src)
target_link_libraries(creative-xf1_core PUBLIC
  Qt6::Core Qt6::Gui Qt6::Network Qt6::Qml Qt6::Quick Qt6::QuickControls2 Qt6::DBus)
target_compile_options(creative-xf1_core PUBLIC -Wall -Wextra)

add_executable(creative-xf1 src/main.cpp src/resources.qrc)
target_link_libraries(creative-xf1 PRIVATE creative-xf1_core)
# One version, set in project() above.
target_compile_definitions(creative-xf1 PRIVATE APP_VERSION="${PROJECT_VERSION}")

# The tests load the real Main.qml, so they carry the resources too.
enable_testing()
add_executable(creative-xf1_tests tests/creative-xf1_tests.cpp src/resources.qrc)
target_link_libraries(creative-xf1_tests PRIVATE creative-xf1_core Qt6::Test Qt6::QuickTest)
# The source tree, for the tests that read the catalogs and bundled presets:
# a packaged build remaps __FILE__, so QFINDTESTDATA cannot find them.
target_compile_definitions(creative-xf1_tests PRIVATE SOURCE_DIR="${CMAKE_SOURCE_DIR}")
add_test(NAME creative-xf1_tests COMMAND creative-xf1_tests)
set_tests_properties(creative-xf1_tests PROPERTIES ENVIRONMENT QT_QPA_PLATFORM=offscreen)

# Protocol, link, presets, EQ math and the backend against the simulated
# speaker. No QML, so no resources.
add_executable(protocol_tests tests/protocol_tests.cpp)
target_link_libraries(protocol_tests PRIVATE creative-xf1_core Qt6::Test)
target_compile_definitions(protocol_tests PRIVATE TEST_DATA_DIR="${CMAKE_SOURCE_DIR}/tests/data")
add_test(NAME protocol_tests COMMAND protocol_tests)
set_tests_properties(protocol_tests PROPERTIES ENVIRONMENT QT_QPA_PLATFORM=offscreen)

# `cmake --install build --prefix ~/.local` puts the app in the launcher
# before it is packaged; a package installs the same files under /usr.
include(GNUInstallDirs)
install(TARGETS creative-xf1 RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
install(FILES share/creative-xf1.desktop DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)
install(FILES share/creative-xf1.svg DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/scalable/apps)
install(FILES LICENSE DESTINATION ${CMAKE_INSTALL_DATADIR}/licenses/creative-xf1)
# A package installs the udev rule under /usr/lib/udev/rules.d, so the
# logged-in user can open the speaker's hidraw node without root.
install(FILES share/70-creative-xf1.rules DESTINATION lib/udev/rules.d)

# A manual check that writes to a real speaker over USB and restores it; off by
# default and never registered with ctest.
option(XF1_HARDWARE_CHECK "Build the hardware check that writes to a real XF1" OFF)
if(XF1_HARDWARE_CHECK)
  add_executable(hardware_check tests/hardware_check.cpp)
  target_link_libraries(hardware_check PRIVATE creative-xf1_core)
endif()

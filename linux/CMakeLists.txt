# SPDX-FileCopyrightText: 2026 AndiArvy
# SPDX-License-Identifier: GPL-3.0-only
# See LICENSE and NOTICE for the license and attribution terms.

find_package(Qt5 5.15 REQUIRED COMPONENTS Widgets Network Concurrent)
find_package(Threads REQUIRED)
find_package(OpenSSL 3 REQUIRED COMPONENTS Crypto)
find_package(PkgConfig REQUIRED)
pkg_check_modules(Capture REQUIRED IMPORTED_TARGET x11-xcb xrandr xcb libswscale libavutil libavcodec x265 gio-2.0 gstreamer-app-1.0 gstreamer-video-1.0 libudev)
pkg_check_modules(QrEncode REQUIRED IMPORTED_TARGET libqrencode)

qt5_add_resources(assets resources.qrc)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS VERSION android-release.txt)
file(STRINGS VERSION ADDI_LINUX_VERSION LIMIT_COUNT 1)
file(STRINGS android-release.txt android LIMIT_COUNT 1)
string(REPLACE " " ";" android "${android}")
list(GET android 0 apk_version)
list(GET android 1 apk_build)
list(GET android 2 apk_digest)
add_library(addi-linux-ui OBJECT window.cpp desktop-theme.cpp host.cpp adb.cpp android-install.cpp network.cpp wifi.cpp
    video.cpp encoder.cpp virtual-display.cpp monitor-layout.cpp native-touch.cpp ${assets})
target_compile_definitions(addi-linux-ui PUBLIC ADDI_LINUX_VERSION="${ADDI_LINUX_VERSION}")
target_compile_definitions(addi-linux-ui PRIVATE ADDI_APK_VERSION="${apk_version}" ADDI_APK_BUILD=${apk_build}
    ADDI_APK_DIGEST="${apk_digest}")
target_link_libraries(addi-linux-ui PUBLIC addi_protocol Qt5::Widgets Qt5::Network Qt5::Concurrent Threads::Threads
    OpenSSL::Crypto PkgConfig::Capture PkgConfig::QrEncode)
target_compile_options(addi-linux-ui PUBLIC -Wall -Wextra -Wpedantic)
add_library(addi-linux-usb OBJECT usb.cpp)
target_link_libraries(addi-linux-usb PRIVATE addi_protocol)
target_compile_options(addi-linux-usb PRIVATE -Wall -Wextra -Wpedantic)
add_executable(addiDisplay-linux main.cpp)
target_link_libraries(addiDisplay-linux PRIVATE addi-linux-ui addi-linux-usb)

add_executable(linux-session-tests ../tests/linux_session.cpp)
target_link_libraries(linux-session-tests PRIVATE addi_protocol)
add_test(NAME linux-session COMMAND linux-session-tests)
add_executable(linux-ui-tests ../tests/linux_ui.cpp)
target_link_libraries(linux-ui-tests PRIVATE addi-linux-ui addi-linux-usb)
add_test(NAME linux-ui COMMAND linux-ui-tests)
set_tests_properties(linux-ui PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
add_executable(linux-layout-tests ../tests/linux_layout.cpp)
target_link_libraries(linux-layout-tests PRIVATE addi-linux-ui addi-linux-usb)
add_executable(linux-usb-tests main.cpp ../tests/linux_usb.cpp)
target_link_libraries(linux-usb-tests PRIVATE addi-linux-ui)

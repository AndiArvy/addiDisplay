# SPDX-FileCopyrightText: 2026 AndiArvy
# SPDX-License-Identifier: LicenseRef-addiDisplay-Proprietary
# See LICENSE for the addiDisplay proprietary terms.

find_package(Qt5 5.15 REQUIRED COMPONENTS Widgets Network)
find_package(Threads REQUIRED)
find_package(OpenSSL 3 REQUIRED COMPONENTS Crypto)
find_package(PkgConfig REQUIRED)
pkg_check_modules(Capture REQUIRED IMPORTED_TARGET x11-xcb xrandr xcb libswscale libavutil libavcodec x265 gio-2.0 gstreamer-app-1.0 gstreamer-video-1.0 libudev)
pkg_check_modules(QrEncode REQUIRED IMPORTED_TARGET libqrencode)

qt5_add_resources(assets resources.qrc)
add_executable(addiDisplay-linux main.cpp window.cpp desktop-theme.cpp host.cpp usb.cpp adb.cpp network.cpp wifi.cpp video.cpp encoder.cpp virtual-display.cpp native-touch.cpp ${assets})
target_link_libraries(addiDisplay-linux PRIVATE addi_protocol Qt5::Widgets Qt5::Network Threads::Threads OpenSSL::Crypto PkgConfig::Capture PkgConfig::QrEncode)
target_compile_options(addiDisplay-linux PRIVATE -Wall -Wextra -Wpedantic)

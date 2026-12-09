find_package(Qt5 5.15 REQUIRED COMPONENTS Widgets)
find_package(Threads REQUIRED)
find_package(PkgConfig REQUIRED)
pkg_check_modules(Capture REQUIRED IMPORTED_TARGET x11-xcb xrandr xcb libswscale libavutil libavcodec x265 gio-2.0 gstreamer-app-1.0 gstreamer-video-1.0 libudev)

qt5_add_resources(assets resources.qrc)
add_executable(addiDisplay-linux main.cpp window.cpp desktop-theme.cpp host.cpp usb.cpp video.cpp encoder.cpp virtual-display.cpp native-touch.cpp ${assets})
target_link_libraries(addiDisplay-linux PRIVATE addi_protocol Qt5::Widgets Threads::Threads PkgConfig::Capture)
target_compile_options(addiDisplay-linux PRIVATE -Wall -Wextra -Wpedantic)

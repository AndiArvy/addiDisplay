// SPDX-FileCopyrightText: 2026 AndiArvy
// SPDX-License-Identifier: GPL-3.0-only
// See LICENSE and NOTICE for the license and attribution terms.

#include <gst/gst.h>
#include "window.hpp"

#include <QApplication>
#include <QCommandLineParser>
#include <QDir>
#include <QDebug>
#include <QIcon>
#include <QStandardPaths>
#include <QTimer>
#include <csignal>
extern "C" {
#include <libavcodec/avcodec.h>
}

namespace {
volatile std::sig_atomic_t exitRequested = 0;
void requestExit(int) { exitRequested = 1; }
}

int main(int argc, char** argv) {
    QApplication app(argc, argv);
    app.setOrganizationName("addiDisplay");
    app.setApplicationName("addiDisplay");
    // Do not export the portable runtime to ADB or the desktop settings app.
    QDir bundle(app.applicationDirPath());
    bundle.cdUp();
    const auto privateLib = bundle.filePath("lib").toLocal8Bit();
    const auto libraryPath = qgetenv("LD_LIBRARY_PATH");
    if (bundle.exists("bin/qt.conf") && bundle.exists("bin/gst-plugin-scanner") &&
        (libraryPath == privateLib || libraryPath.startsWith(privateLib + ':'))) {
        if (libraryPath == privateLib) qunsetenv("LD_LIBRARY_PATH");
        else qputenv("LD_LIBRARY_PATH", libraryPath.mid(privateLib.size() + 1));
        qputenv("GIO_EXTRA_MODULES", bundle.filePath("gio").toLocal8Bit());
        qputenv("GST_PLUGIN_SYSTEM_PATH_1_0", bundle.filePath("gstreamer").toLocal8Bit());
        qputenv("GST_PLUGIN_SCANNER_1_0", bundle.filePath("bin/gst-plugin-scanner").toLocal8Bit());
        const auto cache = QStandardPaths::writableLocation(QStandardPaths::CacheLocation);
        if (!cache.isEmpty() && QDir().mkpath(cache))
            qputenv("GST_REGISTRY_1_0", (cache + "/portable-gstreamer.bin").toLocal8Bit());
    }
    app.setApplicationVersion(ADDI_LINUX_VERSION);
    app.setDesktopFileName("dev.addidisplay.Host");
    app.setWindowIcon(QIcon(":/logo.png"));

    QCommandLineParser parser;
    parser.setApplicationDescription("addiDisplay host for Linux");
    parser.addHelpOption();
    parser.addVersionOption();
    parser.addOption({"check-runtime", "Check GStreamer plugins and HEVC encoder registration, then exit."});
    parser.process(app);
    if (parser.isSet("check-runtime")) {
        gst_init(nullptr, nullptr);
        for (const auto* name : {"pipewiresrc", "appsink", "capsfilter"}) {
            auto* element = gst_element_factory_make(name, nullptr);
            if (!element) {
                qCritical() << "Missing GStreamer element" << name;
                return 1;
            }
            gst_object_unref(element);
        }
        qInfo() << "GStreamer PipeWire and application plugins loaded.";
        for (const auto* name : {"hevc_nvenc", "hevc_vaapi"}) {
            if (!avcodec_find_encoder_by_name(name)) {
                qCritical() << "Missing HEVC encoder" << name;
                return 1;
            }
        }
        qInfo() << "NVENC and VA-API HEVC encoders registered. GPU availability is checked when streaming.";
        return 0;
    }

    addi::linux_host::Window window;
    window.show();

    // Shut down the stream and remove the virtual monitor before ending the session.
    std::signal(SIGINT, requestExit);
    std::signal(SIGTERM, requestExit);
    QTimer signalPoll;
    QObject::connect(&signalPoll, &QTimer::timeout, &app, [&window] {
        if (exitRequested) window.shutdown();
    });
    signalPoll.start(100);
    return app.exec();
}

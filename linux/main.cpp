// SPDX-FileCopyrightText: 2026 AndiArvy
// SPDX-License-Identifier: LicenseRef-addiDisplay-Proprietary
// See LICENSE for the addiDisplay proprietary terms.

#include "window.hpp"

#include <QApplication>
#include <QCommandLineParser>
#include <QIcon>
#include <QTimer>
#include <csignal>

namespace {
volatile std::sig_atomic_t exitRequested = 0;
void requestExit(int) { exitRequested = 1; }
}

int main(int argc, char** argv) {
    QApplication app(argc, argv);
    app.setOrganizationName("addiDisplay");
    app.setApplicationName("addiDisplay");
    app.setApplicationVersion("0.7.6-preview.3");
    app.setWindowIcon(QIcon(":/logo.png"));

    QCommandLineParser parser;
    parser.setApplicationDescription("addiDisplay host for Linux");
    parser.addHelpOption();
    parser.addVersionOption();
    parser.process(app);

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

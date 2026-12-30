// SPDX-FileCopyrightText: 2026 AndiArvy
// SPDX-License-Identifier: GPL-3.0-only
// See LICENSE and NOTICE for the license and attribution terms.

#include "adb.hpp"
#include "modes.hpp"

#include <QProcess>
#include <QStandardPaths>
#include <algorithm>
#include <stdexcept>

namespace addi::linux_host {
namespace {
const auto endpoint = QString("tcp:%1").arg(adbPort);

QString adb(QStringList args, int timeout = 3000) {
    const auto program = QStandardPaths::findExecutable("adb");
    if (program.isEmpty()) throw std::runtime_error("ADB was not found. Install Android Platform Tools and add adb to PATH.");
    QProcess process;
    process.setProcessChannelMode(QProcess::MergedChannels);
    process.start(program, args, QIODevice::ReadOnly);
    if (!process.waitForStarted(1000)) throw std::runtime_error("Could not start ADB.");
    if (!process.waitForFinished(timeout)) {
        process.kill();
        process.waitForFinished(1000);
        throw std::runtime_error("ADB timed out. Check the USB debugging prompt on Android and try again.");
    }
    auto result = QString::fromUtf8(process.readAll());
    if (process.exitStatus() != QProcess::NormalExit || process.exitCode() != 0) {
        if (result.contains("unauthorized", Qt::CaseInsensitive))
            throw std::runtime_error("Unlock Android and approve the USB debugging prompt.");
        if (result.contains("cannot rebind", Qt::CaseInsensitive))
            throw std::runtime_error("ADB port 27183 is already forwarded on Android. Close the other host or remove that reverse mapping.");
        throw std::runtime_error("ADB command failed. Check the USB cable, debugging permissions and Platform Tools.");
    }
    return result;
}

QString deviceCommand(const std::string& serial, const QStringList& command, int timeout = 3000) {
    return adb(QStringList{"-s", QString::fromStdString(serial)} + command, timeout);
}
}

AdbDevices adbDevices() {
    AdbDevices result;
    try {
        const auto output = adb({"devices", "-l"});
        bool header = false;
        for (const auto& line : output.split('\n')) {
            if (!header) { header = line.trimmed() == "List of devices attached"; continue; }
            const auto fields = line.simplified().split(' ');
            if (fields.size() < 2 || fields.first().startsWith('*')) continue;
            auto model = QString("Android device");
            for (const auto& field : fields) {
                if (field.startsWith("model:")) { model = field.mid(6).replace('_', ' '); break; }
            }
            const auto state = fields[1] == "no" && fields.value(2) == "permissions" ? "no permissions" : fields[1];
            result.devices.push_back({fields[0].toStdString(), model.toStdString(), state.toStdString()});
        }
    } catch (const std::exception& error) {
        result.error = error.what();
    }
    return result;
}

AdbReverse::AdbReverse(std::string serial) : serial_(std::move(serial)) {
    const auto packages = deviceCommand(serial_, {"shell", "pm", "list", "packages", "dev.addidisplay"});
    if (std::ranges::none_of(packages.split('\n'), [](const auto& line) { return line.trimmed() == "package:dev.addidisplay"; }))
        throw std::runtime_error("Install the addiDisplay Android app on the selected device first.");
    deviceCommand(serial_, {"reverse", "--no-rebind", endpoint, endpoint});
}

AdbReverse::~AdbReverse() {
    try { deviceCommand(serial_, {"reverse", "--remove", endpoint}, 1500); }
    catch (const std::exception&) {} // Disconnecting USB also removes the device's reverse connection.
}

void AdbReverse::launch(const std::string& token, unsigned divisor, unsigned fps, bool temporary) const {
    auto shell = [&](const QStringList& args) { return deviceCommand(serial_, QStringList{"shell"} + args); };
    shell({"input", "keyevent", "KEYCODE_WAKEUP"});
    shell({"am", "force-stop", "dev.addidisplay"});
    QStringList args{"am", "start", "-n", "dev.addidisplay/.MainActivity", "--es", "token", QString::fromStdString(token),
                     "--es", "resolution", resolutionById(divisor).key, "--ei", "fps", QString::number(fps)};
    if (temporary) args << "--ez" << "temporaryMode" << "true";
    const auto result = shell(args);
    if (result.contains("Error:", Qt::CaseInsensitive) || result.contains("Exception", Qt::CaseInsensitive))
        throw std::runtime_error("Could not open addiDisplay on Android. Unlock the device and check the app installation.");
}

}

// SPDX-FileCopyrightText: 2026 AndiArvy
// SPDX-License-Identifier: GPL-3.0-only

#include "../linux/window.hpp"
#include "../linux/android-install.hpp"
#include <QApplication>
#include <QComboBox>
#include <QCheckBox>
#include <QDir>
#include <QDialog>
#include <QLabel>
#include <QMenu>
#include <QPushButton>
#include <QScrollArea>
#include <QScrollBar>
#include <QSettings>
#include <QSpinBox>
#include <QTemporaryDir>
#include <QToolButton>
#include <QTimer>
#include <iostream>

namespace {
void check(bool ok, QString what) {
    if (!ok) throw std::runtime_error(what.toStdString());
}

template<class T>
T* control(QWidget& parent, const QString& name) {
    for (auto* item : parent.findChildren<T*>()) {
        if (item->accessibleName() == name) return item;
        if (auto* button = qobject_cast<QAbstractButton*>(item); button && button->text() == name)
            return item;
    }
    throw std::runtime_error("Missing " + name.toStdString());
}

void select(QWidget& parent, const QString& name, const QString& option) {
    auto* combo = control<QComboBox>(parent, name);
    const auto index = combo->findText(option);
    check(index >= 0, name + " missing " + option);
    combo->setCurrentIndex(index);
    combo->activated(index);
    QApplication::processEvents();
}

void snapshot(QWidget& window, const QString& name) {
    for (int i = 0; i < 4; ++i) QApplication::processEvents();
    const auto output = qEnvironmentVariable("ADDI_UI_OUTPUT");
    if (!output.isEmpty()) {
        check(QDir().mkpath(output), "snapshot directory");
        check(window.grab().save(output + "/" + name + ".png"), "screenshot");
    }
    for (auto* scroll : window.findChildren<QScrollArea*>()) {
        if (scroll->isVisible())
            check(scroll->horizontalScrollBar()->maximum() == 0, name + " overflows horizontally by " +
                  QString::number(scroll->horizontalScrollBar()->maximum()));
    }
}

void androidInstallation(const QString& path) {
    check(qEnvironmentVariableIsSet("ADDI_FAKE_ADB_LOG"), "requires simulated ADB");
    const auto scenario = qEnvironmentVariable("ADDI_INSTALL_CASE");
    check(addi::linux_host::validApk(path) == (scenario != "damaged"), "APK verification");
    QWidget parent;
    QTimer poll;
    bool submitted = false, completed = false;
    QObject::connect(&poll, &QTimer::timeout, [&] {
        auto* dialog = parent.findChild<QDialog*>();
        if (!dialog || !dialog->isVisible()) return;
        auto* install = control<QPushButton>(*dialog, "Install via ADB");
        auto* devices = control<QComboBox>(*dialog, "Installation device");
        auto* status = control<QLabel>(*dialog, "Installation status");
        if (scenario == "unauthorized") {
            if (!status->text().contains("No authorized device")) return;
            check(!install->isEnabled() && devices->count() == 0, "unauthorized device offered");
        } else if (!submitted) {
            if (!devices->isEnabled()) return;
            check(devices->count() == 2 && devices->currentIndex() == -1 && !install->isEnabled(),
                  "multiple devices require explicit selection");
            devices->setCurrentIndex(devices->findData("chosen"));
            check(install->isEnabled(), "installation disabled");
            if (scenario != "cancel") {
                submitted = true;
                install->click();
                return;
            }
        } else {
            if (install->isVisible()) return;
            const auto expected = scenario == "newer" ? "newer build" :
                scenario == "damaged" ? "APK missing or changed" :
                scenario == "signature" ? "different signing key" :
                scenario == "unconfirmed" ? "verify the installed version" : "verified the Android build";
            check(status->text().contains(expected), status->text());
        }
        completed = true;
        dialog->reject();
    });
    poll.start(20);
    QTimer::singleShot(12000, &parent, [] { throw std::runtime_error("Android installation timed out"); });
    addi::linux_host::showAndroidInstaller(&parent, path);
    check(completed, "installation dialog closed early");
}
}

int main(int argc, char** argv) {
    const bool benchmark = qEnvironmentVariableIsSet("ADDI_TEST_BENCHMARK");
    QTemporaryDir config;
    check(config.isValid(), "temporary config");
    if (!benchmark) qputenv("XDG_CONFIG_HOME", config.path().toUtf8());
    qputenv("XDG_SESSION_TYPE", "x11");
    QApplication app(argc, argv);
    app.setOrganizationName("addiDisplay");
    app.setApplicationName("addiDisplay");
    app.setApplicationVersion(ADDI_LINUX_VERSION);
    if (argc == 3 && QString(argv[1]) == "--test-install") {
        androidInstallation(QString::fromLocal8Bit(argv[2]));
        return 0;
    }
    if (benchmark) {
        check(qEnvironmentVariableIsSet("ADDI_FAKE_ADB_LOG"), "requires simulated ADB");
        addi::linux_host::Window window;
        window.resize(1100, 1050);
        window.show();
        QTimer poll;
        bool started = false;
        QObject::connect(&poll, &QTimer::timeout, [&] {
            auto* use = control<QPushButton>(window, "Use recommendation");
            if (started && use->isVisible()) {
                snapshot(window, "benchmark");
                use->click();
                check(control<QComboBox>(window, "Streaming Quality")->currentText() == "Low Bandwidth",
                      "recommended quality");
                check(control<QPushButton>(window, "Apply changes")->isVisible(), "pending recommendation");
                control<QPushButton>(window, "Discard")->click();
                check(control<QComboBox>(window, "Streaming Quality")->currentText() == "Auto",
                      "discard recommendation");
                auto* disconnect = control<QPushButton>(window, "Disconnect");
                disconnect->click();
                std::cout << "Linux dashboard benchmark and original profile restore passed" << std::endl;
                app.quit();
            } else if (!started) {
                auto* run = control<QPushButton>(window, "Run benchmark");
                if (run->isEnabled()) {
                    started = true;
                    snapshot(window, "streaming");
                    control<QToolButton>(window, "Benchmark")->click();
                    run->click();
                }
            }
        });
        poll.start(100);
        QTimer::singleShot(50000, &app, [] { QCoreApplication::exit(1); });
        return app.exec();
    }
    QSettings settings;
    settings.setValue("theme", "Light");
    settings.sync();
    {
        addi::linux_host::Window window;
        window.show();
        auto click = [&](const QString& name) { control<QPushButton>(window, name)->click(); };
        snapshot(window, "dashboard");
        check(control<QPushButton>(window, "Connect")->isVisible(), "first launch waits for a connection");
        auto* preset = control<QComboBox>(window, "Quick Preset");
        check(preset->count() == 7, "preset count");
        select(window, "Quick Preset", "Gaming");
        check(control<QComboBox>(window, "Resolution")->currentData() == 75, "Gaming resolution");
        check(control<QComboBox>(window, "Target frame rate")->currentData() == 120, "Gaming FPS");
        check(control<QComboBox>(window, "Latency mode")->currentText() == "Ultra Low Latency", "Gaming latency");
        select(window, "Quick Preset", "Power Saving");
        check(control<QCheckBox>(window, "Eco mode")->isChecked(), "Eco mode");
        select(window, "Streaming Quality", "Custom");
        check(preset->currentIndex() == 0, "Editing selects Custom");
        control<QSpinBox>(window, "Target bitrate")->setValue(37);
        control<QToolButton>(window, "Device profiles")->click();
        control<QComboBox>(window, "Profile name")->setEditText("Tablet / desk");
        click("Save profile");
        select(window, "Quick Preset", "Office");
        click("Load");
        check(control<QSpinBox>(window, "Target bitrate")->value() == 37, "custom bitrate");
        check(control<QComboBox>(window, "Target frame rate")->currentData() == 30, "named profile");
        click("Wi-Fi");
        check(control<QComboBox>(window, "Profile name")->count() == 0, "named profiles per method");
        check(control<QComboBox>(window, "Streaming Quality")->currentIndex() == 0, "Wi-Fi defaults");
        click("USB accessory");
        check(control<QComboBox>(window, "Profile name")->count() == 1, "retained USB profile");
        control<QToolButton>(window, "Advanced display settings")->click();
        for (auto* action : control<QPushButton>(window, "Choose theme")->menu()->actions())
            if (action->text() == "Dark") action->trigger();
        window.resize(640, 560);
        snapshot(window, "compact");
        click("Settings");
        check(control<QPushButton>(window, "Show Android APK")->isVisible(), "APK action");
        check(control<QPushButton>(window, "Install via ADB")->isEnabled(), "ADB install while paused");
        snapshot(window, "settings");
        click("Diagnostics");
        click("Run checks");
        snapshot(window, "diagnostics");
        check(control<QPushButton>(window, "Export diagnostic report")->isEnabled(), "report export");
        click("About");
        snapshot(window, "about");
    }
    addi::linux_host::Window reopened;
    reopened.show();
    check(control<QComboBox>(reopened, "Profile name")->count() == 1, "saved profiles survive restart");
    check(control<QSpinBox>(reopened, "Target bitrate")->value() == 37, "stream settings survive restart");
    snapshot(reopened, "dashboard-dark");
    std::cout << "Linux UI presets, profiles, transport defaults, themes, compact layout and diagnostics passed\n";
}

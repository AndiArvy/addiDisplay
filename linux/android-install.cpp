// SPDX-FileCopyrightText: 2026 AndiArvy
// SPDX-License-Identifier: GPL-3.0-only

#include "android-install.hpp"
#include "adb.hpp"
#include <QComboBox>
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QFile>
#include <QFutureWatcher>
#include <QLabel>
#include <QPushButton>
#include <QVBoxLayout>
#include <QtConcurrent/QtConcurrentRun>

namespace addi::linux_host {
QString bundledApk() {
    QDir dir(QCoreApplication::applicationDirPath());
    const bool portable = dir.exists("qt.conf") && dir.exists("gst-plugin-scanner");
    dir.cdUp();
    return dir.filePath(portable ? "addiDisplay.apk" : "share/addidisplay/addiDisplay.apk");
}

bool validApk(const QString& path) {
    QFile file(path);
    QCryptographicHash hash(QCryptographicHash::Sha256);
    return file.open(QIODevice::ReadOnly) && hash.addData(&file) && hash.result().toHex() == ADDI_APK_DIGEST;
}

void showAndroidInstaller(QWidget* parent, const QString& path) {
    class Installer final : public QDialog {
    public:
        using QDialog::QDialog;
        bool installing = false;
        void reject() override { if (!installing) QDialog::reject(); }
    } dialog(parent);
    dialog.setObjectName("streamClose");
    dialog.setWindowTitle("Install or update addiDisplay");
    dialog.setMinimumWidth(420);
    auto* layout = new QVBoxLayout(&dialog);
    layout->setContentsMargins(24, 24, 24, 24);
    layout->setSpacing(14);
    auto* title = new QLabel(QString("Install addiDisplay %1 (build %2) on the selected device? "
        "Installation can close the app on Android.").arg(ADDI_APK_VERSION).arg(ADDI_APK_BUILD));
    title->setWordWrap(true);
    layout->addWidget(title);
    auto* devices = new QComboBox;
    devices->setAccessibleName("Installation device");
    devices->setPlaceholderText("Choose a device");
    devices->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    devices->setEnabled(false);
    layout->addWidget(devices);
    auto* status = new QLabel("Looking for authorized ADB devices…");
    status->setAccessibleName("Installation status");
    status->setTextFormat(Qt::PlainText);
    status->setWordWrap(true);
    layout->addWidget(status);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Cancel);
    auto* confirm = buttons->addButton("Install via ADB", QDialogButtonBox::AcceptRole);
    auto* cancel = buttons->button(QDialogButtonBox::Cancel);
    confirm->setEnabled(false);
    confirm->setAutoDefault(false);
    cancel->setDefault(true);
    layout->addWidget(buttons);
    QObject::connect(cancel, &QPushButton::clicked, &dialog, &QDialog::reject);
    QObject::connect(devices, QOverload<int>::of(&QComboBox::currentIndexChanged), &dialog,
                     [confirm](int i) { confirm->setEnabled(i >= 0); });

    QFutureWatcher<AdbDevices> scan;
    QObject::connect(&scan, &QFutureWatcher<AdbDevices>::finished, &dialog, [&] {
        const auto found = scan.result();
        for (const auto& item : found.devices) {
            if (!item.authorized()) continue;
            const auto serial = QString::fromStdString(item.serial);
            devices->addItem(QString::fromStdString(item.name) + " (" + serial + ")", serial);
        }
        devices->setCurrentIndex(devices->count() == 1 ? 0 : -1);
        devices->setEnabled(devices->count() > 0);
        if (!found.error.empty()) status->setText(QString::fromStdString(found.error));
        else if (!devices->count()) status->setText("No authorized device. Enable USB debugging, unlock Android and approve the prompt.");
        else status->setText("Check the device name and serial number before installing.");
    });
    QFutureWatcher<QString> install;
    QObject::connect(confirm, &QPushButton::clicked, &dialog, [&] {
        const auto serial = devices->currentData().toString().toStdString();
        if (serial.empty() || dialog.installing) return;
        dialog.installing = true;
        devices->setEnabled(false);
        confirm->setEnabled(false);
        cancel->setEnabled(false);
        status->setText("Installing… Check Android for a permission prompt.");
        install.setFuture(QtConcurrent::run([path, serial]() -> QString {
            if (!validApk(path)) return "APK missing or changed. Extract the full package or reinstall addiDisplay.";
            try {
                installReceiver(serial, path.toStdString(), ADDI_APK_BUILD);
                return "Installed addiDisplay " ADDI_APK_VERSION " and verified the Android build.";
            } catch (const std::exception& error) {
                return QString::fromUtf8(error.what());
            }
        }));
    });
    QObject::connect(&install, &QFutureWatcher<QString>::finished, &dialog, [&] {
        dialog.installing = false;
        status->setText(install.result());
        confirm->hide();
        cancel->setText("Close");
        cancel->setEnabled(true);
    });
    scan.setFuture(QtConcurrent::run(adbDevices));
    dialog.exec();
}
}

// SPDX-FileCopyrightText: 2026 AndiArvy
// SPDX-License-Identifier: GPL-3.0-only

#pragma once

#include <QString>
class QWidget;

namespace addi::linux_host {
QString bundledApk();
bool validApk(const QString& path);
void showAndroidInstaller(QWidget* parent, const QString& path);
}

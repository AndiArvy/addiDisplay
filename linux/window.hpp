// SPDX-FileCopyrightText: 2026 AndiArvy
// SPDX-License-Identifier: LicenseRef-addiDisplay-Proprietary
// See LICENSE for the addiDisplay proprietary terms.

#pragma once

#include "host.hpp"
#include <QWidget>
#include <memory>

class QCloseEvent;
class QResizeEvent;

namespace addi::linux_host {

class Window : public QWidget {
public:
    Window();
    ~Window() override;
    void shutdown();

protected:
    void changeEvent(QEvent* event) override;
    void closeEvent(QCloseEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;

private:
    struct Ui;
    std::unique_ptr<Ui> ui_;
};

}

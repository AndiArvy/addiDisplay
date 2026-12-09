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

#pragma once

#include "host.hpp"
#include <QWidget>
#include <memory>

class QResizeEvent;

namespace addi::linux_host {

class Window : public QWidget {
public:
    Window();
    ~Window() override;

protected:
    void resizeEvent(QResizeEvent* event) override;

private:
    struct Ui;
    std::unique_ptr<Ui> ui_;
};

}

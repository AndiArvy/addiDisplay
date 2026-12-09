#include "window.hpp"
#include "desktop-theme.hpp"
#include "usb.hpp"
#include "virtual-display.hpp"

#include <QApplication>
#include <QCheckBox>
#include <QClipboard>
#include <QCloseEvent>
#include <QComboBox>
#include <QDateTime>
#include <QDebug>
#include <QDesktopServices>
#include <QFile>
#include <QFontDatabase>
#include <QGridLayout>
#include <QLabel>
#include <QMenu>
#include <QMessageBox>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QProcess>
#include <QStandardPaths>
#include <QSaveFile>
#include <QScopedValueRollback>
#include <QScreen>
#include <QScrollArea>
#include <QSettings>
#include <QSlider>
#include <QStackedWidget>
#include <QStyle>
#include <QSystemTrayIcon>
#include <QTimer>
#include <QToolButton>
#include <QUrl>
#include <QXmlStreamReader>
#include <QFileDialog>
#include <QJsonDocument>
#include <QJsonObject>
#include <array>
#include <cerrno>
#include <deque>
#include <unistd.h>

namespace addi::linux_host {
namespace {

QString q(std::string_view value) {
    return QString::fromUtf8(value.data(), static_cast<int>(value.size()));
}

bool waylandSession() {
    return qEnvironmentVariable("XDG_SESSION_TYPE") == "wayland" ||
           QGuiApplication::platformName().startsWith("wayland");
}

bool gnomeSession() {
    return qEnvironmentVariable("XDG_CURRENT_DESKTOP").contains("GNOME", Qt::CaseInsensitive);
}

class ComboBox final : public QComboBox {
public:
    // The stylesheet's drop-down uses more space than Qt reserves in its size hints.
    QSize sizeHint() const override { return QComboBox::sizeHint() + QSize(4, 0); }
    QSize minimumSizeHint() const override { return QComboBox::minimumSizeHint() + QSize(4, 0); }
protected:
    void paintEvent(QPaintEvent* event) override {
        QComboBox::paintEvent(event);
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setPen(QPen(palette().color(QPalette::WindowText), 1.2, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        const qreal x = width() - 20;
        const qreal y = height() / 2.0;
        painter.drawPolyline(QPolygonF{{QPointF(x - 3, y - 1), QPointF(x, y + 2), QPointF(x + 3, y - 1)}});
    }
};

class Switch final : public QCheckBox {
public:
    Switch() { setFixedSize(44, 24); }
    void appearance(const QMap<QString, QString>& colors) {
        accent_ = QColor(colors["Accent"]);
        background_ = QColor(colors["ControlBg"]);
        muted_ = QColor(colors["Muted"]);
        on_ = QColor(colors["OnSwitch"]);
        update();
    }
protected:
    bool hitButton(const QPoint& point) const override { return rect().contains(point); }
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        if (!isEnabled()) p.setOpacity(0.55);
        p.setPen(hasFocus() || isChecked() ? accent_ : muted_);
        p.setBrush(isChecked() ? accent_ : background_);
        p.drawRoundedRect(QRectF(1, 1, 42, 22), 11, 11);
        p.setPen(Qt::NoPen);
        p.setBrush(isChecked() ? on_ : muted_);
        p.drawEllipse(QRectF(isChecked() ? 26 : 5, 5, 14, 14));
    }
private:
    QColor accent_, background_, muted_, on_;
};

QLabel* label(const QString& value, const char* role = nullptr, bool wrap = false) {
    auto* widget = new QLabel(value);
    widget->setTextFormat(Qt::PlainText);
    if (role) widget->setObjectName(role);
    widget->setWordWrap(wrap);
    return widget;
}

QPushButton* button(const QString& value, const char* role = nullptr) {
    auto* widget = new QPushButton(value);
    if (role) widget->setObjectName(role);
    return widget;
}

QVBoxLayout* card(QLayout* parent, int padding = 20) {
    auto* panel = new QWidget;
    panel->setObjectName("card");
    if (parent) parent->addWidget(panel);
    auto* layout = new QVBoxLayout(panel);
    layout->setContentsMargins(padding, padding, padding, padding);
    layout->setSpacing(8);
    return layout;
}

void line(QVBoxLayout* layout) {
    auto* rule = new QFrame;
    rule->setObjectName("line");
    rule->setFixedHeight(1);
    layout->addWidget(rule);
}

QVBoxLayout* expand(QVBoxLayout* layout, const QString& title, QLabel* status = nullptr) {
    auto* header = new QToolButton;
    header->setText(title);
    header->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    header->setCheckable(true);
    header->setArrowType(Qt::RightArrow);
    header->setSizePolicy(QSizePolicy::Maximum, QSizePolicy::Preferred);
    if (status) {
        header->setObjectName("checkTitle");
        auto* row = new QHBoxLayout;
        row->setSpacing(6);
        row->addWidget(header);
        row->addWidget(status);
        row->addStretch();
        layout->addLayout(row);
    } else {
        layout->addWidget(header);
    }
    auto* body = new QWidget;
    auto* inner = new QVBoxLayout(body);
    inner->setContentsMargins(status ? 20 : 0, 0, 0, status ? 4 : 0);
    layout->addWidget(body);
    body->hide();
    QObject::connect(header, &QToolButton::toggled, body, [header, body](bool open) {
        header->setArrowType(open ? Qt::DownArrow : Qt::RightArrow);
        body->setVisible(open);
    });
    return inner;
}

QBoxLayout* row(QVBoxLayout* layout, const QString& title, const QString& description, QWidget* action,
                QLabel* status = nullptr) {
    line(layout);
    auto* columns = new QBoxLayout(QBoxLayout::LeftToRight);
    columns->setContentsMargins(0, 4, 0, 4);
    columns->setSpacing(10);
    auto* text = new QVBoxLayout;
    text->setSpacing(4);
    text->addWidget(label(title, "rowTitle", true));
    if (status) text->addWidget(status);
    text->addWidget(label(description, "description", true));
    columns->addLayout(text, 1);
    columns->addWidget(action);
    layout->addLayout(columns);
    return columns;
}

QWidget* transportSelector(const QString& name) {
    auto* selector = new QWidget;
    selector->setObjectName("selector");
    selector->setAccessibleName(name);
    selector->setMaximumWidth(384);
    auto* options = new QHBoxLayout(selector);
    options->setContentsMargins(4, 4, 4, 4);
    options->setSpacing(2);
    const std::array<QString, 3> methods{"USB accessory", "ADB", "Wi-Fi"};
    for (const auto& method : methods) {
        const bool supported = method == "USB accessory";
        auto* item = button(method, "transport");
        item->setCheckable(true);
        item->setAutoExclusive(true);
        item->setChecked(supported);
        item->setEnabled(supported);
        item->setToolTip(supported ? "Direct USB cable connection." : "Unavailable in the Linux USB Accessory preview");
        options->addWidget(item, 1);
    }
    return selector;
}

QMap<QString, QString> readTheme(bool dark) {
    QFile file(dark ? ":/Dark.xaml" : ":/Light.xaml");
    file.open(QIODevice::ReadOnly);
    QXmlStreamReader reader(&file);
    QMap<QString, QString> colors;
    while (!reader.atEnd()) {
        reader.readNext();
        if (reader.isStartElement() && reader.name() == "SolidColorBrush")
            colors[reader.attributes().value("x:Key").toString()] = reader.attributes().value("Color").toString();
    }
    return colors;
}

QIcon icon(const QString& name, const QColor& color, const QColor& accent = {}, const QColor& surface = {}) {
    const bool device = name == "device";
    QPixmap pixmap(device ? QSize(54, 46) : QSize(20, 20));
    pixmap.fill(Qt::transparent);
    QPainter p(&pixmap);
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(QPen(color, 1.35, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    if (device) {
        p.drawRoundedRect(QRectF(3, 7, 40, 27), 4, 4);
        p.drawLine(8, 13, 37, 13);
        p.drawLine(20, 34, 20, 40);
        p.drawLine(12, 40, 27, 40);
        p.setBrush(surface);
        p.setPen(QPen(accent, 1.5));
        p.drawRoundedRect(QRectF(35, 18, 16, 25), 3, 3);
        p.drawLine(40, 38, 46, 38);
    } else if (name == "Dashboard") {
        const QPolygonF roof{{QPointF(3, 10), QPointF(10, 4), QPointF(17, 10)}};
        p.drawPolyline(roof);
        p.drawPolyline(QPolygonF{{QPointF(5, 9), QPointF(5, 16), QPointF(9, 16), QPointF(9, 12),
                                 QPointF(12, 12), QPointF(12, 16), QPointF(15, 16), QPointF(15, 9)}});
    } else if (name == "Settings") {
        p.drawEllipse(QPointF(10, 10), 3, 3);
        for (int i = 0; i < 8; ++i) {
            p.save();
            p.translate(10, 10);
            p.rotate(i * 45);
            p.drawLine(0, 5, 0, 7);
            p.restore();
        }
        p.drawEllipse(QPointF(10, 10), 5, 5);
    } else if (name == "Diagnostics") {
        p.drawRect(QRectF(3.5, 4, 13, 12));
        p.drawPolyline(QPolygonF{{QPointF(5, 12), QPointF(7.5, 12), QPointF(9, 7),
                                 QPointF(12, 14), QPointF(13, 11), QPointF(15, 11)}});
    } else if (name == "About") {
        p.drawEllipse(QPointF(10, 10), 7, 7);
        p.drawPoint(10, 6);
        p.drawLine(10, 9, 10, 14);
    } else if (name == "USB accessory") {
        p.drawLine(10, 4, 10, 15);
        p.drawPolyline(QPolygonF{{QPointF(8, 6), QPointF(10, 4), QPointF(12, 6)}});
        p.drawPolyline(QPolygonF{{QPointF(10, 12), QPointF(6, 9), QPointF(6, 7)}});
        p.drawPolyline(QPolygonF{{QPointF(10, 10), QPointF(14, 7), QPointF(14, 5)}});
        p.drawEllipse(QPointF(10, 16), 1, 1);
    } else if (name == "ADB") {
        p.drawRect(QRectF(3, 5, 14, 10));
        p.drawPolyline(QPolygonF{{QPointF(6, 8), QPointF(8, 10), QPointF(6, 12)}});
        p.drawLine(10, 12, 14, 12);
    } else if (name == "Wi-Fi") {
        p.drawArc(QRectF(1, 5, 18, 18), 48 * 16, 84 * 16);
        p.drawArc(QRectF(4, 8, 12, 12), 49 * 16, 82 * 16);
        p.drawArc(QRectF(7, 11, 6, 6), 50 * 16, 80 * 16);
        p.drawPoint(10, 15);
    } else if (name == "Dark") {
        QPainterPath moon, inset;
        moon.addEllipse(QRectF(3, 3, 14, 14));
        inset.addEllipse(QRectF(8, 1, 13, 13));
        p.drawPath(moon.subtracted(inset));
    } else if (name == "Light") {
        p.drawEllipse(QPointF(10, 10), 4, 4);
        for (int i = 0; i < 8; ++i) {
            p.drawLine(10, 2, 10, 4);
            p.translate(10, 10);
            p.rotate(45);
            p.translate(-10, -10);
        }
    }
    return QIcon(pixmap);
}

class Graph final : public QWidget {
public:
    explicit Graph(int maximum) : maximum_(maximum) {
        setMinimumSize(98, 57);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    }
    void appearance(const QMap<QString, QString>& colors) {
        accent_ = QColor(colors["Accent"]);
        grid_ = QColor(colors["Line"]);
        text_ = QColor(colors["Muted"]);
        update();
    }
    void clear() { points_.clear(); target_ = 0; update(); }
    void sample(double value, double target = 0) {
        target_ = target;
        if (points_.size() == 60) points_.pop_front();
        points_.push_back(value);
        update();
    }
protected:
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        QFont font = p.font();
        font.setPixelSize(11);
        p.setFont(font);
        const QRectF plot(28, 7, width() - 32, height() - 24);
        p.setPen(grid_);
        for (int i = 0; i < 3; ++i) {
            double y = plot.top() + i * plot.height() / 2;
            p.drawLine(QPointF(plot.left(), y), QPointF(plot.right(), y));
        }
        p.setPen(text_);
        p.drawText(QRectF(0, 0, 22, 14), Qt::AlignRight, QString::number(maximum_));
        p.drawText(QRectF(0, plot.bottom() - 8, 22, 14), Qt::AlignRight, "0");
        p.drawText(QRectF(plot.left(), plot.bottom() + 4, plot.width(), 14), Qt::AlignLeft, "60 s ago");
        p.drawText(QRectF(plot.left(), plot.bottom() + 4, plot.width(), 14), Qt::AlignRight, "Now");
        auto ordinate = [&](double value) { return plot.bottom() - plot.height() * std::clamp(value / maximum_, 0.0, 1.0); };
        if (target_) {
            p.setPen(QPen(text_, 1, Qt::DashLine));
            p.drawLine(QPointF(plot.left(), ordinate(target_)), QPointF(plot.right(), ordinate(target_)));
        }
        QPolygonF path;
        double x = plot.right() - (points_.empty() ? 0 : points_.size() - 1) * plot.width() / 59;
        for (auto value : points_) {
            path << QPointF(x, ordinate(value));
            x += plot.width() / 59;
        }
        if (!path.empty()) {
            p.setPen(QPen(accent_, 1.5));
            p.drawPolyline(path);
            p.drawPoint(path.back());
        }
    }
private:
    std::deque<double> points_;
    int maximum_;
    double target_ = 0;
    QColor accent_, grid_, text_;
};

QString phaseLabel(Phase phase) {
    switch (phase) {
    case Phase::paused: return "Auto-connect paused";
    case Phase::waiting: return "Waiting for device";
    case Phase::pairing: return "Connecting";
    case Phase::streaming: return "Streaming";
    case Phase::error: return "Connection needs attention";
    }
    return {};
}

const std::array<QString, 4> pages{"Dashboard", "Settings", "Diagnostics", "About"};

struct CheckResult {
    QString title, status, detail;
    const char* tone = "neutral";
};
}

struct Window::Ui {
    explicit Ui(Window* window);
    Window* window;
    Host host;
    QSettings prefs;
    DesktopTheme desktopTheme;
    QMap<QString, QString> colors;
    QWidget *sidebar = nullptr, *deviceImage = nullptr, *displayCard = nullptr, *performanceCard = nullptr;
    QLabel *brand = nullptr, *version = nullptr, *deviceIcon = nullptr, *pageTitle = nullptr, *footer = nullptr;
    QLabel *badge = nullptr, *device = nullptr, *summary = nullptr, *statusText = nullptr, *usbId = nullptr;
    QLabel *qualityValue = nullptr, *bandwidthValue = nullptr, *qualityHint = nullptr, *encoder = nullptr;
    QLabel *performanceState = nullptr, *sent = nullptr, *target = nullptr, *latency = nullptr, *mbps = nullptr, *activeTarget = nullptr;
    QLabel *displaySetup = nullptr;
    QLabel *healthIcon = nullptr, *health = nullptr, *healthDetail = nullptr, *healthComponents = nullptr, *healthError = nullptr;
    QLabel *checks = nullptr, *checkTime = nullptr, *sessionState = nullptr, *reportFeedback = nullptr, *usbSetupState = nullptr;
    QLabel *touchState = nullptr;
    QComboBox *encoderSelect = nullptr, *resolution = nullptr, *frameRate = nullptr, *devices = nullptr, *outputs = nullptr;
    QComboBox *touchMethod = nullptr;
    Switch *touchQuick = nullptr, *touchSettings = nullptr;
    QSlider *quality = nullptr, *bandwidth = nullptr;
    QPushButton *start = nullptr, *pause = nullptr, *apply = nullptr, *theme = nullptr;
    QPushButton *copyReport = nullptr, *exportReport = nullptr;
    QSystemTrayIcon* tray = nullptr;
    Qt::WindowStates trayWindowState = Qt::WindowNoState;
    std::array<QPushButton*, 4> nav{};
    std::array<QBoxLayout*, 5> settingRows{};
    std::array<Graph*, 3> graphs{};
    QStackedWidget* stack = nullptr;
    QGridLayout* dashboard = nullptr;
    QBoxLayout* actions = nullptr;
    QVBoxLayout *body = nullptr, *hero = nullptr, *checkResults = nullptr;
    QWidget *errorDetails = nullptr, *touchOptions = nullptr;
    QString themeChoice;
    QString lastReport;
    Status current;
    unsigned lastSample = 0;
    bool pending = false, expanded = false, columns = false, darkTheme = false;
    bool inTray = false, closePromptOpen = false, shuttingDown = false;

    void showPage(int index);
    void dashboardPage(QVBoxLayout* layout);
    void settingsPage(QVBoxLayout* layout);
    void diagnosticsPage(QVBoxLayout* layout);
    void aboutPage(QVBoxLayout* layout);
    void setTheme(const QString& choice);
    bool systemPrefersDark() const;
    void systemThemeChanged();
    bool moveToTray(Qt::WindowStates previousState);
    void restoreWindow();
    void reflow();
    void scan();
    void connectUsb();
    void update();
    void runChecks();
    void refreshOutputs();
    void arrangeDisplays();
    void changed();
    void setTouch(bool enabled);
};

Window::Ui::Ui(Window* owner) : window(owner), desktopTheme(gnomeSession(), [this] { systemThemeChanged(); }) {
    window->setWindowTitle("addiDisplay");
    window->resize(1100, 800);
    window->setMinimumSize(640, 520);
    tray = new QSystemTrayIcon(QIcon(":/logo.png"), window);
    tray->setToolTip("addiDisplay");
    auto* trayMenu = new QMenu(window);
    auto* openWindow = trayMenu->addAction("Open addiDisplay");
    trayMenu->addSeparator();
    auto* quit = trayMenu->addAction("Quit addiDisplay");
    tray->setContextMenu(trayMenu);
    QObject::connect(openWindow, &QAction::triggered, window, [this] { restoreWindow(); });
    QObject::connect(tray, &QSystemTrayIcon::activated, window, [this](QSystemTrayIcon::ActivationReason reason) {
        if (reason == QSystemTrayIcon::Trigger || reason == QSystemTrayIcon::DoubleClick) restoreWindow();
    });
    QObject::connect(quit, &QAction::triggered, window, [this] {
        if (host.status().phase == Phase::streaming) restoreWindow();
        if (window->close()) window->shutdown();
    });
    auto* shell = new QHBoxLayout(window);
    shell->setContentsMargins(0, 0, 0, 0);
    shell->setSpacing(0);
    sidebar = new QWidget;
    sidebar->setObjectName("sidebar");
    shell->addWidget(sidebar);
    auto* side = new QVBoxLayout(sidebar);
    side->setContentsMargins(10, 23, 14, 14);
    side->setSpacing(4);
    auto* identity = new QHBoxLayout;
    identity->setContentsMargins(6, 0, 0, 0);
    identity->setSpacing(9);
    auto* logo = new QLabel;
    QPixmap mark(32, 32);
    mark.fill(Qt::transparent);
    {
        QPainter p(&mark);
        p.setRenderHint(QPainter::Antialiasing);
        p.setRenderHint(QPainter::SmoothPixmapTransform);
        QPainterPath mask;
        mask.addRoundedRect(QRectF(0, 0, 32, 32), 8, 8);
        p.setClipPath(mask);
        p.drawPixmap(mark.rect(), QPixmap(":/logo.png"));
    }
    logo->setPixmap(mark);
    logo->setToolTip("addiDisplay");
    identity->addWidget(logo);
    brand = label("addiDisplay", "brand");
    identity->addWidget(brand, 1);
    side->addLayout(identity);
    side->addSpacing(23);

    for (int i = 0; i < 4; ++i) {
        if (i == 3) side->addStretch();
        nav[i] = button(pages[i], "nav");
        nav[i]->setCheckable(true);
        nav[i]->setIconSize(QSize(20, 20));
        nav[i]->setAccessibleName(pages[i]);
        nav[i]->setToolTip(pages[i]);
        side->addWidget(nav[i]);
        QObject::connect(nav[i], &QPushButton::clicked, window, [this, i] { showPage(i); });
    }
    theme = button("Theme", "nav");
    theme->setAccessibleName("Choose theme");
    theme->setToolTip("Choose theme");
    theme->setIconSize(QSize(20, 20));
    auto* themeMenu = new QMenu(theme);
    for (const auto* choice : {"Light", "Dark", "System"}) {
        auto* action = themeMenu->addAction(choice);
        action->setCheckable(true);
        QObject::connect(action, &QAction::triggered, window, [this, choice] {
            prefs.setValue("theme", choice);
            setTheme(choice);
        });
    }
    theme->setMenu(themeMenu);
    side->addWidget(theme);
    side->addSpacing(6);
    version = label("v" + QApplication::applicationVersion().section('-', 0, 0), "metricLabel");
    version->setToolTip(QApplication::applicationVersion());
    version->setContentsMargins(12, 0, 0, 0);
    side->addWidget(version);

    auto* area = new QWidget;
    area->setObjectName("main");
    shell->addWidget(area, 1);
    body = new QVBoxLayout(area);
    body->setSpacing(18);
    pageTitle = label("Dashboard", "pageTitle");
    body->addWidget(pageTitle);
    stack = new QStackedWidget;
    body->addWidget(stack, 1);
    footer = label({}, "description", true);
    body->addWidget(footer);

    using Builder = void (Ui::*)(QVBoxLayout*);
    const std::array<Builder, 4> builders{&Ui::dashboardPage, &Ui::settingsPage, &Ui::diagnosticsPage, &Ui::aboutPage};
    for (const auto build : builders) {
        auto* scroll = new QScrollArea;
        scroll->setFrameShape(QFrame::NoFrame);
        scroll->setWidgetResizable(true);
        scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        auto* content = new QWidget;
        scroll->setWidget(content);
        auto* layout = new QVBoxLayout(content);
        layout->setContentsMargins(0, 0, 4, 0);
        layout->setSpacing(16);
        (this->*build)(layout);
        layout->addStretch();
        stack->addWidget(scroll);
    }

    refreshOutputs();
    scan();
    showPage(0);
    setTheme(prefs.value("theme", "System").toString());
    reflow();
    update();

    QObject::connect(qApp, &QGuiApplication::screenAdded, window, [this] { refreshOutputs(); });
    QObject::connect(qApp, &QGuiApplication::screenRemoved, window, [this] { refreshOutputs(); });
    QObject::connect(qApp, &QGuiApplication::paletteChanged, window, [this] { systemThemeChanged(); });
    auto* timer = new QTimer(window);
    QObject::connect(timer, &QTimer::timeout, window, [this] { update(); });
    timer->start(250);
    auto* discovery = new QTimer(window);
    QObject::connect(discovery, &QTimer::timeout, window, [this] { scan(); });
    discovery->start(1000);

    if (prefs.value("usbAutoConnect", true).toBool() && outputs->currentIndex() >= 0)
        connectUsb();
}

void Window::Ui::dashboardPage(QVBoxLayout* layout) {
    hero = card(layout, 24);
    auto* top = new QHBoxLayout;
    top->setSpacing(16);
    deviceImage = new QWidget;
    deviceImage->setObjectName("deviceImage");
    deviceImage->setFixedSize(76, 70);
    auto* imageLayout = new QHBoxLayout(deviceImage);
    imageLayout->setContentsMargins(0, 0, 0, 0);
    deviceIcon = new QLabel;
    deviceIcon->setAlignment(Qt::AlignCenter);
    imageLayout->addWidget(deviceIcon);
    top->addWidget(deviceImage);

    auto* heading = new QVBoxLayout;
    heading->setSpacing(3);
    badge = label({}, "badge", true);
    device = label("Android device", "deviceName", true);
    summary = label("USB accessory", "description", true);
    heading->addWidget(badge);
    heading->addWidget(device);
    heading->addWidget(summary);
    top->addLayout(heading, 1);
    auto* arrange = button("Arrange displays");
    QObject::connect(arrange, &QPushButton::clicked, window, [this] { arrangeDisplays(); });
    top->addWidget(arrange);
    hero->addLayout(top);

    statusText = label({}, "description", true);
    hero->addSpacing(4);
    hero->addWidget(statusText);
    hero->addSpacing(6);
    line(hero);
    hero->addSpacing(4);

    actions = new QBoxLayout(QBoxLayout::LeftToRight);
    auto* connection = new QVBoxLayout;
    connection->setSpacing(5);
    connection->addWidget(label("Connection method", "description"));
    connection->addWidget(transportSelector("Connection method"));
    actions->addLayout(connection, 1);

    auto* connectionActions = new QWidget;
    auto* buttons = new QHBoxLayout(connectionActions);
    buttons->setContentsMargins(0, 0, 0, 0);
    start = button("Connect", "primary");
    pause = button("Pause auto-connect", "danger");
    auto* guide = button("Connection guide", "quiet");
    QObject::connect(start, &QPushButton::clicked, window, [this] { connectUsb(); });
    QObject::connect(pause, &QPushButton::clicked, window, [this] {
        prefs.setValue("usbAutoConnect", false);
        host.pause();
        update();
    });
    QObject::connect(guide, &QPushButton::clicked, window, [this] { showPage(2); runChecks(); });
    buttons->addWidget(start);
    buttons->addWidget(pause);
    buttons->addWidget(guide);
    actions->addWidget(connectionActions, 0, Qt::AlignBottom | Qt::AlignRight);
    hero->addLayout(actions);

    auto* details = expand(hero, "Device details");
    devices = new ComboBox;
    devices->setAccessibleName("Connected Android device");
    details->addWidget(devices);
    usbId = label({}, "description", true);
    details->addWidget(usbId);
    auto* refresh = button("Refresh devices");
    details->addWidget(refresh, 0, Qt::AlignLeft);
    QObject::connect(refresh, &QPushButton::clicked, window, [this] { scan(); });
    QObject::connect(devices, QOverload<int>::of(&QComboBox::activated), window, [this] {
        prefs.setValue("port", devices->currentData());
        scan();
        if (current.phase != Phase::paused) connectUsb();
    });

    dashboard = new QGridLayout;
    dashboard->setSpacing(16);
    layout->addLayout(dashboard);
    auto* display = card(nullptr);
    displayCard = display->parentWidget();
    display->addWidget(label("Display settings", "sectionTitle"));
    auto* selections = new QGridLayout;
    selections->setColumnStretch(0, 3);
    selections->setColumnStretch(1, 2);
    selections->setHorizontalSpacing(12);
    selections->addWidget(label("Resolution", "description"), 0, 0);
    selections->addWidget(label("Frame rate", "description"), 0, 1);
    resolution = new ComboBox;
    resolution->setAccessibleName("Resolution");
    resolution->addItem("Native", 1);
    resolution->addItem("Half (½)", 2);
    resolution->addItem("Quarter (¼)", 4);
    resolution->setCurrentIndex(std::max(0, resolution->findData(prefs.value("divisor", 1))));
    frameRate = new ComboBox;
    frameRate->setAccessibleName("Target frame rate");
    for (auto rate : {60, 90, 120}) frameRate->addItem(QString("%1 FPS").arg(rate), rate);
    frameRate->setCurrentIndex(std::max(0, frameRate->findData(prefs.value("fps", 60))));
    selections->addWidget(resolution, 1, 0);
    selections->addWidget(frameRate, 1, 1);
    display->addLayout(selections);

    auto addSlider = [display](const QString& title, QLabel*& value, int min, int max, int initial) {
        display->addSpacing(7);
        auto* fields = new QHBoxLayout;
        fields->addWidget(label(title, "description"), 1);
        value = label({}, "rowTitle");
        fields->addWidget(value);
        display->addLayout(fields);
        auto* slider = new QSlider(Qt::Horizontal);
        slider->setAccessibleName(title);
        slider->setRange(min, max);
        slider->setValue(initial);
        display->addWidget(slider);
        return slider;
    };
    quality = addSlider("Image quality", qualityValue, 1, 100, prefs.value("quality", 33).toInt());
    bandwidth = addSlider("Max bandwidth", bandwidthValue, 3, 120, prefs.value("bandwidth", 120).toInt());
    qualityHint = label({}, "description", true);
    display->addWidget(qualityHint);
    apply = button("Apply changes", "primary");
    apply->hide();
    display->addWidget(apply, 0, Qt::AlignLeft);
    QObject::connect(apply, &QPushButton::clicked, window, [this] {
        if (current.phase != Phase::paused) connectUsb();
        else {
            pending = false;
            apply->hide();
        }
    });
    QObject::connect(resolution, QOverload<int>::of(&QComboBox::activated), window, [this] { changed(); });
    QObject::connect(frameRate, QOverload<int>::of(&QComboBox::activated), window, [this] { changed(); });
    QObject::connect(quality, &QSlider::valueChanged, window, [this] { changed(); });
    QObject::connect(bandwidth, &QSlider::valueChanged, window, [this] { changed(); });
    display->addStretch();
    display->addSpacing(10);
    line(display);
    auto* advanced = expand(display, "Advanced display settings");
    advanced->addWidget(label("HEVC encoder", "description"));
    encoderSelect = new ComboBox;
    encoderSelect->setAccessibleName("HEVC encoder");
    for (const auto choice : {EncoderChoice::automatic, EncoderChoice::nvencFast, EncoderChoice::nvencQuality,
                              EncoderChoice::vaapi, EncoderChoice::x265})
        encoderSelect->addItem(q(encoderLabel(choice)), q(encoderKey(choice)));
    encoderSelect->setCurrentIndex(std::max(0, encoderSelect->findData(prefs.value("encoder", "auto"))));
    advanced->addWidget(encoderSelect);
    QObject::connect(encoderSelect, QOverload<int>::of(&QComboBox::activated), window, [this] { changed(); });
    encoder = label("No active encoder", "description", true);
    advanced->addWidget(encoder);
    auto* touchRow = new QHBoxLayout;
    touchRow->addWidget(label("Touch input", "description"), 1);
    touchQuick = new Switch;
    touchQuick->setAccessibleName("Enable touch input");
    touchQuick->setToolTip("Changing touch input restarts an active stream.");
    touchQuick->setChecked(prefs.value("touch", false).toBool());
    touchRow->addWidget(touchQuick);
    advanced->addLayout(touchRow);
    QObject::connect(touchQuick, &QCheckBox::clicked, window, [this](bool enabled) { setTouch(enabled); });

    auto* performance = card(nullptr);
    performanceCard = performance->parentWidget();
    auto* perfHeading = new QHBoxLayout;
    perfHeading->addWidget(label("Performance", "sectionTitle"), 1);
    performanceState = label("No active stream", "metricLabel");
    perfHeading->addWidget(performanceState);
    performance->addLayout(perfHeading);
    auto* labels = new QHBoxLayout;
    labels->addWidget(label("Sent FPS", "metricLabel"), 1);
    target = label("Target — FPS", "metricLabel");
    labels->addWidget(target);
    performance->addLayout(labels);
    sent = label("—", "largeMetric");
    performance->addWidget(sent);
    graphs[0] = new Graph(144);
    performance->addWidget(graphs[0]);

    auto* metrics = new QHBoxLayout;
    metrics->setSpacing(14);
    auto metric = [&](int index, const QString& name, const QString& units, int maximum, QLabel*& value) {
        auto* section = new QVBoxLayout;
        section->setSpacing(1);
        section->addWidget(label(name, "metricLabel"));
        auto* reading = new QHBoxLayout;
        value = label("—", "metric");
        reading->addWidget(value, 0, Qt::AlignBottom);
        reading->addWidget(label(units, "metricLabel"), 1, Qt::AlignBottom);
        section->addLayout(reading);
        graphs[index] = new Graph(maximum);
        section->addWidget(graphs[index]);
        metrics->addLayout(section, 1);
    };
    metric(1, "Encode latency", "ms", 40, latency);
    metric(2, "Video bandwidth", "Mbps", 144, mbps);
    performance->addLayout(metrics);
    performance->addStretch();
    line(performance);
    auto* stats = expand(performance, "Advanced statistics");
    activeTarget = label("No active stream", "description", true);
    stats->addWidget(activeTarget);
}

void Window::Ui::settingsPage(QVBoxLayout* layout) {
    auto* connection = card(layout);
    connection->addWidget(label("Connection", "sectionTitle"));
    usbSetupState = label({}, "settingStatus", true);
    auto* setup = button("Connection guide");
    settingRows[0] = row(connection, "USB accessory", "Connect a supported Android device over a USB data cable.", setup, usbSetupState);
    QObject::connect(setup, &QPushButton::clicked, window, [this] { showPage(2); runChecks(); });
    auto* compatibility = expand(connection, "USB compatibility and file transfer");
    compatibility->addWidget(label("If the device is missing, select File transfer on Android and check USB access in Diagnostics. "
                                   "Pause auto-connect and reconnect the cable to return to file transfer.", "description", true));

    auto* display = card(layout);
    display->addWidget(label("Linux display", "sectionTitle"));
    outputs = new ComboBox;
    outputs->setAccessibleName("Capture display");
    outputs->setMinimumWidth(140);
    displaySetup = label({}, "description", true);
    settingRows[1] = row(display, "Capture display", "Choose which display to send to Android.", outputs);
    auto* arrange = button("Arrange displays");
    settingRows[2] = row(display, "Display arrangement", "Position your monitors in the desktop display settings.", arrange, displaySetup);
    QObject::connect(arrange, &QPushButton::clicked, window, [this] { arrangeDisplays(); });
    QObject::connect(outputs, QOverload<int>::of(&QComboBox::activated), window, [this] {
        prefs.setValue(waylandSession() ? "waylandOutput" : "x11Output", outputs->currentData());
        if (current.phase != Phase::paused) connectUsb();
    });

    auto* input = card(layout);
    input->addWidget(label("Touch input", "sectionTitle"));
    touchSettings = new Switch;
    touchSettings->setAccessibleName("Enable touch input");
    touchSettings->setChecked(touchQuick->isChecked());
    settingRows[3] = row(input, "Enable touch input", "Control the virtual display from Android. Changing this restarts the stream.", touchSettings);
    touchOptions = new QWidget;
    input->addWidget(touchOptions);
    auto* options = new QVBoxLayout(touchOptions);
    options->setContentsMargins(0, 0, 0, 0);
    touchMethod = new ComboBox;
    touchMethod->setAccessibleName("Touch method");
    touchMethod->addItem("Pointer (tap and drag)", "pointer");
    touchMethod->addItem("Native touchscreen (multitouch)", "native");
    touchMethod->setCurrentIndex(std::max(0, touchMethod->findData(prefs.value("touchMethod", "pointer"))));
    settingRows[4] = row(options, "Touch method", "Use Pointer for tap and drag, or Native touchscreen for multitouch.", touchMethod);
    QObject::connect(touchMethod, QOverload<int>::of(&QComboBox::activated), window, [this] {
        prefs.setValue("touchMethod", touchMethod->currentData());
        if (touchSettings->isChecked() && current.phase != Phase::paused) connectUsb();
    });
    touchState = label({}, "settingStatus", true);
    input->addWidget(touchState);
    QObject::connect(touchSettings, &QCheckBox::clicked, window, [this](bool enabled) { setTouch(enabled); });
}

void Window::Ui::diagnosticsPage(QVBoxLayout* layout) {
    auto* connection = card(layout);
    connection->addWidget(label("Connection health", "sectionTitle"));
    connection->addSpacing(6);
    auto* state = new QHBoxLayout;
    healthIcon = label("ⓘ", "healthIcon");
    state->addWidget(healthIcon);
    health = label({}, "healthState", true);
    state->addWidget(health, 1);
    connection->addLayout(state);
    healthDetail = label({}, "description", true);
    connection->addWidget(healthDetail);
    healthComponents = label({}, "description", true);
    healthComponents->hide();
    connection->addWidget(healthComponents);
    errorDetails = new QWidget;
    auto* error = new QVBoxLayout(errorDetails);
    error->setContentsMargins(0, 0, 0, 0);
    healthError = label({}, "description", true);
    expand(error, "Connection details")->addWidget(healthError);
    errorDetails->hide();
    connection->addWidget(errorDetails);

    auto* diagnostics = card(layout);
    diagnostics->addWidget(label("Connection checks", "sectionTitle"));
    diagnostics->addSpacing(4);
    diagnostics->addWidget(label("Connection method", "description"));
    diagnostics->addWidget(transportSelector("Diagnostic connection method"));
    auto* buttons = new QHBoxLayout;
    auto* run = button("Run checks", "primary");
    auto* setup = button("Go to connection setup");
    buttons->addWidget(run);
    buttons->addWidget(setup);
    buttons->addStretch();
    diagnostics->addSpacing(4);
    diagnostics->addLayout(buttons);
    diagnostics->addSpacing(4);
    checks = label("Run checks for USB access, the display session and the video stream.", "description", true);
    diagnostics->addWidget(checks);
    checkTime = label({}, "description", true);
    checkTime->hide();
    diagnostics->addWidget(checkTime);
    checkResults = new QVBoxLayout;
    checkResults->setSpacing(0);
    diagnostics->addLayout(checkResults);
    QObject::connect(run, &QPushButton::clicked, window, [this] { runChecks(); });
    QObject::connect(setup, &QPushButton::clicked, window, [this] { showPage(0); });

    auto* data = card(layout);
    data->addWidget(label("Troubleshooting data", "sectionTitle"));
    sessionState = label({}, "rowTitle", true);
    data->addWidget(sessionState);
    data->addWidget(label("The report contains the last connection check results.", "description", true));
    auto* reportActions = new QHBoxLayout;
    copyReport = button("Copy diagnostic summary");
    exportReport = button("Export diagnostic report");
    copyReport->setEnabled(false);
    exportReport->setEnabled(false);
    reportActions->addWidget(copyReport);
    reportActions->addWidget(exportReport);
    reportActions->addStretch();
    data->addSpacing(4);
    data->addLayout(reportActions);
    reportFeedback = label({}, "description", true);
    reportFeedback->hide();
    data->addWidget(reportFeedback);
    QObject::connect(copyReport, &QPushButton::clicked, window, [this] {
        QApplication::clipboard()->setText(lastReport);
        reportFeedback->setText("Diagnostic summary copied.");
        reportFeedback->show();
    });
    QObject::connect(exportReport, &QPushButton::clicked, window, [this] {
        const auto path = QFileDialog::getSaveFileName(window, "Export diagnostic report",
                                                      "addidisplay-linux.json", "JSON (*.json)");
        if (path.isEmpty()) return;
        QSaveFile file(path);
        const auto data = QJsonDocument(QJsonObject{{"connection", "USB accessory"},
                                                   {"host", "Linux"}, {"checks", lastReport}}).toJson();
        const bool saved = file.open(QIODevice::WriteOnly) && file.write(data) == data.size() && file.commit();
        reportFeedback->setText(saved ? "Diagnostic report exported." : "Export failed. Choose a writable location.");
        reportFeedback->show();
    });
}

void Window::Ui::aboutPage(QVBoxLayout* layout) {
    auto* about = card(layout);
    about->addWidget(label("addiDisplay", "deviceName"));
    about->addWidget(label("v" + QApplication::applicationVersion(), "description"));
    about->addSpacing(12);
    about->addWidget(label("Extend your Linux desktop to Android over a USB data cable.", nullptr, true));
    about->addWidget(label("Enable touch under Settings → Touch input. Enable the FPS overlay in Android Settings.", "description", true));
    about->addSpacing(8);
    about->addWidget(label("Minimize to the system tray to keep streaming. Closing during a stream asks what to do.", "description", true));
    auto* support = card(layout);
    support->addWidget(label("Developer and support", "sectionTitle"));
    auto* github = button("AndiArvy on GitHub");
    auto* sponsor = button("Support on GitHub", "primary");
    auto* links = new QHBoxLayout;
    links->addWidget(github);
    links->addWidget(sponsor);
    links->addStretch();
    support->addSpacing(4);
    support->addLayout(links);
    QObject::connect(github, &QPushButton::clicked, window, [] {
        QDesktopServices::openUrl(QUrl("https://github.com/AndiArvy"));
    });
    QObject::connect(sponsor, &QPushButton::clicked, window, [] {
        QDesktopServices::openUrl(QUrl("https://github.com/sponsors/AndiArvy"));
    });
}

void Window::Ui::showPage(int index) {
    stack->setCurrentIndex(index);
    pageTitle->setText(index == 3 ? "About addiDisplay" : pages[index]);
    for (int i = 0; i < 4; ++i) nav[i]->setChecked(i == index);
}

void Window::Ui::setTheme(const QString& choice) {
    themeChoice = choice;
    const bool dark = choice == "Dark" || (choice == "System" && systemPrefersDark());
    darkTheme = dark;
    colors = readTheme(dark);
    QString sheet = R"(
      QWidget { color: @Ink; font-family: "@UiFont"; font-size: 13px; }
      QWidget#sidebar { background: @Sidebar; }
      QWidget#main, QScrollArea, QScrollArea > QWidget > QWidget { background: @Background; }
      QWidget#card { background: @Card; border: 1px solid @Line; border-radius: 12px; }
      QMessageBox#streamClose { background: @Card; }
      QLabel { background: transparent; }
      QWidget#deviceImage { background: @ControlBg; border-radius: 12px; }
      QWidget#selector { background: @ControlBg; border-radius: 8px; }
      QFrame#line { background: @Line; border: 0; }
      QLabel#pageTitle { font-size: 30px; font-weight: 500; }
      QLabel#brand { font-size: 17px; font-weight: 500; }
      QLabel#sectionTitle { font-size: 18px; font-weight: 500; }
      QLabel#deviceName, QLabel#metric { font-size: 26px; font-weight: 500; }
      QLabel#largeMetric { font-size: 36px; font-weight: 500; }
      QLabel#metricLabel, QLabel#badge { font-size: 12px; color: @Muted; }
      QLabel#badge { font-weight: 500; }
      QLabel#description { color: @Muted; }
      QLabel#rowTitle { font-weight: 500; }
      QLabel#settingStatus { color: @Muted; font-weight: 500; }
      QLabel#healthState { font-size: 16px; font-weight: 500; }
      QLabel#healthIcon { font-size: 16px; }
      QLabel#checkStatus { color: @Muted; }
      QLabel#checkStatus[tone="pass"] { color: @Success; }
      QLabel#checkStatus[tone="warn"] { color: @Warning; }
      QLabel#checkStatus[tone="error"] { color: @Error; }
      QPushButton, QComboBox { background: @ControlBg; border: 1px solid transparent; border-radius: 8px; padding: 8px 11px; }
      QPushButton:hover, QComboBox:hover { background: @ControlHover; }
      QPushButton:focus, QComboBox:focus { border-color: @Accent; }
      QPushButton:disabled { color: @Muted; }
      QPushButton#primary { background: @PrimaryFill; color: @OnAccent; }
      QPushButton#primary:hover { background: @PrimaryHover; }
      QPushButton#danger { background: @DangerFill; color: @Error; }
      QPushButton#danger:hover { background: @DangerHover; }
      QPushButton#nav, QPushButton#quiet, QPushButton#transport { background: transparent; }
      QPushButton#nav { text-align: left; padding: 9px 10px; min-height: 20px; }
      QPushButton#nav::menu-indicator { image: none; width: 0; }
      QPushButton#nav:checked { background: @SidebarSelected; border: 1px solid transparent; border-left: 2px solid @Accent; }
      QPushButton#nav:hover, QPushButton#quiet:hover, QPushButton#transport:hover { background: @HoverBg; }
      QPushButton#transport:checked { background: @SelectedBg; color: @Accent; }
      QPushButton#transport[enabled="true"] { font-weight: 500; }
      QPushButton#transport { padding: 6px 5px; }
      QComboBox::drop-down { border: 0; width: 26px; }
      QComboBox::down-arrow { width: 0; height: 0; }
      QComboBox QAbstractItemView, QMenu, QToolTip { background: @Card; color: @Ink; border: 1px solid @Line; selection-background-color: @SelectedBg; selection-color: @Ink; }
      QMenu::item { padding: 7px 18px; }
      QMenu::item:selected { background: @SelectedBg; }
      QToolButton { border: 1px solid transparent; border-radius: 5px; padding: 4px 6px 4px 0; }
      QToolButton#checkTitle { font-weight: 500; }
      QToolButton:hover { background: @HoverBg; }
      QToolButton:focus { border-color: @Accent; }
      QSlider { min-height: 18px; }
      QSlider::groove:horizontal { height: 4px; background: @Line; border-radius: 2px; }
      QSlider::sub-page:horizontal { background: @Accent; border-radius: 2px; }
      QSlider::handle:horizontal { background: @Accent; width: 14px; height: 14px; margin: -5px 0; border-radius: 7px; }
      QScrollBar:vertical { width: 8px; background: @Background; margin: 0; }
      QScrollBar::handle:vertical { background: @Line; border-radius: 4px; min-height: 24px; }
      QScrollBar::sub-line, QScrollBar::add-line { height: 0; }
    )";
    // Replace longer names first (e.g. AccentHover before Accent).
    auto keys = colors.keys();
    std::sort(keys.begin(), keys.end(), [](const auto& a, const auto& b) { return a.size() > b.size(); });
    for (const auto& key : keys) sheet.replace("@" + key, colors[key]);
    const auto families = QFontDatabase().families();
    const auto uiFont = families.contains("Segoe UI") ? QString("Segoe UI") :
        families.contains("Ubuntu") ? QString("Ubuntu") : QApplication::font().family();
    sheet.replace("@UiFont", uiFont);
    window->setStyleSheet(sheet);
    for (int i = 0; i < 4; ++i) nav[i]->setIcon(icon(pages[i], QColor(colors["Muted"])));
    for (auto* transport : window->findChildren<QPushButton*>("transport"))
        transport->setIcon(icon(transport->text(), QColor(colors[transport->isChecked() ? "Accent" : "Muted"])));
    theme->setIcon(icon(dark ? "Dark" : "Light", QColor(colors["Muted"])));
    for (auto* action : theme->menu()->actions()) action->setChecked(action->text() == choice);
    deviceIcon->setPixmap(icon("device", QColor(colors["Muted"]), QColor(colors["Accent"]),
                               QColor(colors["ControlBg"])).pixmap(54, 46));
    touchQuick->appearance(colors);
    touchSettings->appearance(colors);
    for (auto* graph : graphs) graph->appearance(colors);
    reflow();
    update();
}

bool Window::Ui::systemPrefersDark() const {
    return desktopTheme.prefersDark().value_or(QApplication::palette().color(QPalette::Window).lightness() < 128);
}

void Window::Ui::systemThemeChanged() {
    if (themeChoice == "System" && systemPrefersDark() != darkTheme) setTheme("System");
}

bool Window::Ui::moveToTray(Qt::WindowStates previousState) {
    if (!QSystemTrayIcon::isSystemTrayAvailable()) return false;
    trayWindowState = previousState & (Qt::WindowMaximized | Qt::WindowFullScreen);
    inTray = true;
    tray->show();
    const bool iconifiedX11 = window->isMinimized() && QGuiApplication::platformName() == "xcb";
    window->hide();
    // A hidden X11 window can retain iconic window-manager hints after unmapping.
    // Recreate its native surface when restoring, without recreating the host.
    if (iconifiedX11) window->destroy();
    return true;
}

void Window::Ui::restoreWindow() {
    if (!inTray) return;
    inTray = false;
    window->setWindowState(trayWindowState);
    window->show();
    window->raise();
    window->activateWindow();
    tray->hide();
}

void Window::Ui::reflow() {
    const int width = window->width();
    const bool wideNav = width >= 850;
    brand->setVisible(wideNav);
    version->setVisible(wideNav);
    for (int i = 0; i < 4; ++i) nav[i]->setText(wideNav ? pages[i] : QString{});
    theme->setText(wideNav ? themeChoice + " ⌃" : QString{});
    sidebar->setFixedWidth(wideNav ? std::max(186, sidebar->sizeHint().width()) : 64);
    const int gutter = std::max(24, (width - sidebar->width() - 1240) / 2);
    body->setContentsMargins(gutter, 28, gutter, 12);
    const int heroPadding = wideNav ? 24 : 16;
    hero->setContentsMargins(heroPadding, heroPadding, heroPadding, heroPadding);
    const bool wideCards = width >= 960;
    if (!expanded || columns != wideCards) {
        dashboard->removeWidget(displayCard);
        dashboard->removeWidget(performanceCard);
        dashboard->addWidget(displayCard, 0, 0);
        dashboard->addWidget(performanceCard, wideCards ? 0 : 1, wideCards ? 1 : 0);
        dashboard->setColumnStretch(0, 1);
        dashboard->setColumnStretch(1, wideCards ? 1 : 0);
        columns = wideCards;
        expanded = true;
    }
    actions->setDirection(width >= 1040 ? QBoxLayout::LeftToRight : QBoxLayout::TopToBottom);
    const bool compactSettings = width < 760;
    for (auto* setting : settingRows) {
        setting->setDirection(compactSettings ? QBoxLayout::TopToBottom : QBoxLayout::LeftToRight);
        setting->setAlignment(setting->itemAt(1)->widget(), compactSettings ? Qt::AlignLeft : Qt::AlignVCenter);
    }
}

void Window::Ui::arrangeDisplays() {
    if (QStandardPaths::findExecutable("gnome-control-center").size() &&
        QProcess::startDetached("gnome-control-center", {"display"}))
        return;
    if (QProcess::startDetached("xfce4-display-settings", {})) return;
    if (QProcess::startDetached("kcmshell5", {"kcm_kscreen"})) return;
    showPage(1);
    outputs->setFocus();
}

void Window::Ui::refreshOutputs() {
    const auto previous = outputs->currentData();
    outputs->clear();
    QString preferred;
    if (waylandSession()) {
        preferred = q(virtualOutput);
        outputs->addItem("Extend desktop (virtual display)", preferred);
        displaySetup->setText("The GNOME Wayland display appears in system settings while USB streaming is active.");
    } else {
        const auto* primary = QGuiApplication::primaryScreen();
        if (primary) preferred = primary->name();
        if (QGuiApplication::platformName() == "xcb") {
            for (const auto* screen : QGuiApplication::screens()) {
                const bool extended = primary && !primary->geometry().intersects(screen->geometry());
                if (extended && preferred == primary->name()) preferred = screen->name();
                outputs->addItem(QString("%1 · %2 × %3").arg(screen->name()).arg(screen->size().width()).arg(screen->size().height()),
                                 screen->name());
            }
        }
        displaySetup->setText("To extend on Xorg, enable a second output in system Display Settings and select it here. "
                              "For an automatic virtual display, sign in to GNOME Wayland.");
    }

    const auto saved = previous.isValid() ? previous :
        prefs.value(waylandSession() ? "waylandOutput" : "x11Output", preferred);
    const auto index = outputs->findData(saved);
    if (index >= 0) outputs->setCurrentIndex(index);
    else if (!waylandSession() && !saved.toString().isEmpty() && outputs->count()) {
        outputs->addItem(saved.toString() + " · Disconnected", saved);
        outputs->setCurrentIndex(outputs->count() - 1);
    }
    outputs->setEnabled(outputs->count() > 0);
}

void Window::Ui::scan() {
    const auto list = usbDevices();
    const QString selected = prefs.value("port").toString();
    const auto previous = devices->currentData().toString();
    const QString automatic = "Automatic (one Android device)";
    QStringList names{automatic};
    for (const auto& item : list) names << QString("%1 · USB %2").arg(q(item.name), q(item.port));
    if (!selected.isEmpty() && std::ranges::none_of(list, [&](const auto& item) { return q(item.port) == selected; }))
        names << QString("USB %1 · Disconnected").arg(selected);
    QStringList old;
    for (int i = 0; i < devices->count(); ++i) old << devices->itemText(i);
    if (old != names || previous != selected) {
        devices->clear();
        devices->addItem(automatic, QString{});
        for (const auto& item : list)
            devices->addItem(QString("%1 · USB %2").arg(q(item.name), q(item.port)), q(item.port));
        if (devices->findData(selected) < 0)
            devices->addItem(names.back(), selected);
        devices->setCurrentIndex(std::max(0, devices->findData(selected)));
    }
    const auto visible = std::ranges::find_if(list, [&](const auto& item) {
        return selected.isEmpty() ? list.size() == 1 : q(item.port) == selected;
    });
    usbId->setText(visible == list.end() ? "Connect a supported Android device." :
        QString("USB %1:%2 · %3").arg(visible->vendor, 4, 16, QChar('0')).arg(visible->product, 4, 16, QChar('0'))
            .arg(visible->accessory() ? "Accessory mode" : "Startup mode"));
    usbSetupState->setText(usbId->text());
}

void Window::Ui::connectUsb() {
    prefs.setValue("usbAutoConnect", true);
    Settings settings;
    settings.port = devices->currentData().toString().toStdString();
    settings.output = outputs->currentData().toString().toStdString();
    settings.divisor = resolution->currentData().toUInt();
    settings.fps = frameRate->currentData().toUInt();
    settings.image = {static_cast<unsigned>(quality->value()), static_cast<unsigned>(bandwidth->value())};
    settings.encoder = encoderChoice(encoderSelect->currentData().toString().toStdString());
    settings.touch = touchQuick->isChecked();
    settings.touchMode = touchMethod->currentData() == "native" ? TouchMode::native : TouchMode::pointer;
    pending = false;
    apply->hide();
    host.start(std::move(settings));
    update();
}

void Window::Ui::changed() {
    prefs.setValue("divisor", resolution->currentData());
    prefs.setValue("fps", frameRate->currentData());
    prefs.setValue("quality", quality->value());
    prefs.setValue("bandwidth", bandwidth->value());
    prefs.setValue("encoder", encoderSelect->currentData());
    pending = current.phase != Phase::paused;
    apply->setVisible(pending);
    update();
}

void Window::Ui::setTouch(bool enabled) {
    touchQuick->setChecked(enabled);
    touchSettings->setChecked(enabled);
    prefs.setValue("touch", enabled);
    if (current.phase != Phase::paused) connectUsb();
    else update();
}

void Window::Ui::update() {
    if (inTray && !QSystemTrayIcon::isSystemTrayAvailable()) restoreWindow();
    const auto next = host.status();
    const bool live = next.phase == Phase::streaming;
    const bool connecting = next.phase == Phase::pairing;
    const auto state = phaseLabel(next.phase);
    const auto detail = q(next.detail);
    if (next.phase != current.phase) tray->setToolTip("addiDisplay · " + state);
    if (next.phase != current.phase || next.detail != current.detail)
        qInfo().noquote() << state + " — " + detail;
    if (!next.touchStatus.empty() && next.touchStatus != current.touchStatus)
        qInfo().noquote() << q(next.touchStatus);
    badge->setText("●  " + state);
    badge->setStyleSheet(QString("color: %1;").arg(colors[live ? "Success" : next.phase == Phase::error ? "Error" : "Muted"]));
    device->setText(next.device.empty() ? "Android device" : q(next.device));
    QString mode;
    if (next.mode.width) mode = QString("%1 × %2").arg(next.mode.width).arg(next.mode.height);
    if (next.mode.nativeWidth) {
        for (int i = 0; i < resolution->count(); ++i) {
            const auto divisor = resolution->itemData(i).toUInt();
            const auto name = divisor == 1 ? "Native" : divisor == 2 ? "Half" : "Quarter";
            const auto description = QString("%1 (%2 × %3)").arg(name)
                .arg((next.mode.nativeWidth / divisor) & ~1u).arg((next.mode.nativeHeight / divisor) & ~1u);
            if (resolution->itemText(i) != description) resolution->setItemText(i, description);
        }
    }
    summary->setText(mode.isEmpty() ? "USB accessory" : "USB accessory · " + mode);
    if (live && !waylandSession() && QGuiApplication::screens().size() == 1)
        statusText->setText("Mirroring the only X11 display. Desktop extension needs a second X11 output or GNOME Wayland.");
    else
        statusText->setText(detail);
    footer->setText(live ? "Streaming via USB accessory" : state);
    const bool failed = next.phase == Phase::error;
    healthIcon->setText(live ? "✓" : failed ? "⚠" : "ⓘ");
    healthIcon->setStyleSheet(QString("color: %1;").arg(colors[live ? "Success" : failed ? "Error" : "Muted"]));
    health->setText(next.phase == Phase::paused ? "Paused" : state);
    healthDetail->setText(failed ? "USB accessory" : "USB accessory · " + detail);
    healthError->setText(detail);
    errorDetails->setVisible(failed);
    sessionState->setText(live ? "Streaming via USB accessory" : "No active stream");
    start->setVisible(next.phase == Phase::paused || next.phase == Phase::error);
    pause->setVisible(next.phase != Phase::paused);
    pause->setText(live ? "Disconnect" : connecting ? "Cancel connection" : "Pause auto-connect");
    qualityValue->setText(QString("%1%").arg(quality->value()));
    bandwidthValue->setText(QString("%1 Mbps").arg(bandwidth->value()));
    apply->setVisible(pending);
    if (next.targetMbps && !pending) qualityHint->setText(QString("Encoder target %1 Mbps.").arg(next.targetMbps));
    else qualityHint->setText("Bitrate depends on the negotiated resolution.");
    auto encoding = live ? QString("Active encoder · %1").arg(q(encoderLabel(next.encoder))) : QString("No active encoder");
    if (live && !next.encoderFallback.empty()) encoding += "\n" + q(next.encoderFallback);
    encoder->setText(encoding);
    const bool supportsTouch = waylandSession();
    touchQuick->setEnabled(supportsTouch);
    touchSettings->setEnabled(supportsTouch);
    touchMethod->setEnabled(supportsTouch);
    touchOptions->setVisible(supportsTouch && touchSettings->isChecked());
    const auto touchDescription = supportsTouch ? q(next.touchStatus) :
        QString("Touch input requires the GNOME Wayland virtual display.");
    touchState->setText(touchDescription);
    touchState->setVisible(!touchDescription.isEmpty());
    touchQuick->setToolTip(touchDescription.isEmpty() ? "Changing touch input restarts an active stream." : touchDescription);
    performanceState->setText(live ? "● Live" : "No active stream");
    performanceState->setStyleSheet(QString("color: %1;").arg(colors[live ? "Success" : "Muted"]));
    target->setText(live ? QString("Target %1 FPS").arg(next.mode.fps) : "Target — FPS");
    activeTarget->setText(live ? QString("%1 · %2 FPS · HEVC\nCaptured FPS · %3")
        .arg(mode).arg(next.mode.fps).arg(next.captureFps, 0, 'f', 0) : "No active stream");
    sent->setText(next.sample ? QString::number(next.sentFps, 'f', 0) : "—");
    latency->setText(next.sample ? QString::number(next.encodeMs, 'f', 1) : "—");
    mbps->setText(next.sample ? QString::number(next.mbps, 'f', 1) : "—");
    if (!live || next.sample < lastSample)
        for (auto* graph : graphs) graph->clear();
    if (live && next.sample && next.sample != lastSample) {
        graphs[0]->sample(next.sentFps, next.mode.fps);
        graphs[1]->sample(next.encodeMs);
        graphs[2]->sample(next.mbps);
        qInfo().noquote() << q(encoderLabel(next.encoder)) << mode << "target" << next.mode.fps
                          << "FPS, sent" << sent->text() << "FPS, captured" << QString::number(next.captureFps, 'f', 0)
                          << "FPS, encode" << latency->text() << "ms, video" << mbps->text() << "Mbps";
    }
    lastSample = next.sample;
    current = next;
}

void Window::Ui::runChecks() {
    refreshOutputs();
    scan();
    const auto state = host.status();
    const bool live = state.phase == Phase::streaming;
    std::vector<CheckResult> results;

    if (waylandSession()) {
        results.push_back({"Virtual display", live ? "Active" : gnomeSession() ? "GNOME detected" : "Wayland detected",
                           live ? "The GNOME virtual monitor is present and sending frames." :
                                  "Start a USB stream to check virtual monitor creation. The monitor requires GNOME Wayland and PipeWire.",
                           live ? "pass" : "neutral"});
    } else if (outputs->count() > 1) {
        results.push_back({"Virtual display", "Multiple X11 outputs", "Select an active output in Settings to stream it."});
    } else {
        results.push_back({"Virtual display", outputs->count() ? "Single X11 output" : "No active X11 output",
                           "Use an active X11 output to mirror the desktop, "
                           "or sign in to GNOME Wayland for an automatically created monitor."});
    }
    results.push_back({"HEVC encoder", live ? "Active" : "Not tested",
                       live ? q(encoderLabel(state.encoder)) +
                                  (state.encoderFallback.empty() ? QString{} : "\n" + q(state.encoderFallback)) :
                              QString("Start a stream to check the selected encoder. Choose an encoder in Advanced display settings."),
                       live ? "pass" : "neutral"});

    const auto list = usbDevices();
    QStringList usbDetails;
    bool accessible = false, permissionNeeded = false;
    for (const auto& item : list) {
        const auto prefix = QString("USB %1:%2").arg(item.vendor, 4, 16, QChar('0')).arg(item.product, 4, 16, QChar('0'));
        try {
            Usb handle(item);
            usbDetails << prefix + (item.accessory() ? " · Accessory mode" : " · Startup mode");
            accessible = true;
        } catch (const UsbError& error) {
            usbDetails << prefix + " · " + q(error.what());
            permissionNeeded |= error.code == EACCES || error.code == EPERM;
        }
    }
    const auto usbStatus = accessible ? "Ready" : list.empty() ? "Device missing" :
        permissionNeeded ? "Permission needed" : "Unavailable";
    if (list.empty()) usbDetails << "Connect a supported Android device using a USB data cable.";
    if (permissionNeeded) usbDetails << "Install the USB access rule from the Linux setup guide and reconnect the cable.";
    results.push_back({"USB accessory", usbStatus, usbDetails.join('\n'), accessible ? "pass" : "warn"});
    results.push_back({"Android receiver", live ? "Connected" : state.phase == Phase::pairing ? "Connecting" : "Inactive",
                       live ? "The Android receiver negotiated a USB streaming session." :
                              "Open addiDisplay on Android, select USB Accessory and allow access when prompted.",
                       live ? "pass" : "neutral"});
    if (waylandSession()) {
        const bool writable = access("/dev/uinput", W_OK) == 0;
        const bool nativeSelected = touchSettings->isChecked() && touchMethod->currentData() == "native";
        results.push_back({"Native touchscreen", writable ? "Device access ready" : nativeSelected ? "Permission needed" : "Optional setup",
                           writable ? "This session can open /dev/uinput. Select Native touchscreen in Touch input to use it." :
                                      "Set up /dev/uinput access using the optional rule in the Linux setup guide.",
                           writable ? "pass" : nativeSelected ? "warn" : "neutral"});
    }
    results.push_back({"Video stream", live ? "Streaming" : state.phase == Phase::error || state.phase == Phase::pairing ?
                           phaseLabel(state.phase) : QString("Inactive"),
                       live ? QString("%1 × %2 · %3 FPS · HEVC").arg(state.mode.width).arg(state.mode.height).arg(state.mode.fps) :
                              q(state.detail),
                       live ? "pass" : state.phase == Phase::error ? "error" : "neutral"});

    while (auto* item = checkResults->takeAt(0)) {
        delete item->widget();
        delete item;
    }
    QStringList report;
    for (const auto& result : results) {
        auto* resultRow = new QWidget;
        auto* resultLayout = new QVBoxLayout(resultRow);
        resultLayout->setContentsMargins(0, 0, 0, 0);
        resultLayout->setSpacing(2);
        line(resultLayout);
        const std::string_view tone(result.tone);
        const QString symbol = tone == "pass" ? "✓" : (tone == "warn" || tone == "error") ? "⚠" : "ⓘ";
        auto* status = label(symbol + "  " + result.status, "checkStatus", true);
        status->setProperty("tone", result.tone);
        status->setAccessibleName(result.status);
        expand(resultLayout, result.title, status)->addWidget(label(result.detail, "description", true));
        checkResults->addWidget(resultRow);
        report << result.title + " — " + result.status + "\n" + result.detail;
    }
    lastReport = report.join("\n\n");
    checks->setText("Checks complete. Expand a result for details and next steps.");
    checkTime->setText("Last checked " + QLocale().toString(QDateTime::currentDateTime(), QLocale::ShortFormat));
    checkTime->show();
    healthComponents->setText(QString("USB accessory: %1 · Virtual display: %2").arg(usbStatus, results.front().status));
    healthComponents->show();
    copyReport->setEnabled(true);
    exportReport->setEnabled(true);
    reportFeedback->hide();
}

Window::Window() {
    setObjectName("main");
    ui_ = std::make_unique<Ui>(this);
}

Window::~Window() = default;

void Window::shutdown() {
    ui_->shuttingDown = true;
    QApplication::quit();
}

void Window::changeEvent(QEvent* event) {
    QWidget::changeEvent(event);
    if (!ui_ || ui_->inTray || event->type() != QEvent::WindowStateChange || !isMinimized()) return;
    const auto previousState = static_cast<QWindowStateChangeEvent*>(event)->oldState();
    QTimer::singleShot(0, this, [this, previousState] {
        if (isVisible() && isMinimized()) ui_->moveToTray(previousState);
    });
}

void Window::closeEvent(QCloseEvent* event) {
    if (!ui_ || ui_->shuttingDown || ui_->host.status().phase != Phase::streaming)
        return QWidget::closeEvent(event);

    event->ignore();
    if (ui_->closePromptOpen) return;
    const QScopedValueRollback<bool> prompt(ui_->closePromptOpen, true);
    const bool hasTray = QSystemTrayIcon::isSystemTrayAvailable();
    QMessageBox confirm(QMessageBox::Question, "Close addiDisplay?", "Streaming is active.",
                        QMessageBox::NoButton, this);
    confirm.setObjectName("streamClose");
    confirm.setInformativeText(hasTray ? "Minimize to the system tray to keep streaming." :
                                        "Minimize the window to keep streaming.");
    auto* minimize = confirm.addButton(hasTray ? "Minimize to tray" : "Minimize", QMessageBox::ActionRole);
    auto* close = confirm.addButton("Close and stop streaming", QMessageBox::DestructiveRole);
    auto* cancel = confirm.addButton(QMessageBox::Cancel);
    confirm.setDefaultButton(minimize);
    confirm.setEscapeButton(cancel);
    confirm.exec();
    if (ui_->shuttingDown || confirm.clickedButton() == close) event->accept();
    else if (confirm.clickedButton() == minimize && !ui_->moveToTray(windowState())) showMinimized();
}

void Window::resizeEvent(QResizeEvent* event) {
    QWidget::resizeEvent(event);
    if (ui_) ui_->reflow();
}
}

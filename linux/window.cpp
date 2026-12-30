// SPDX-FileCopyrightText: 2026 AndiArvy
// SPDX-License-Identifier: GPL-3.0-only
// See LICENSE and NOTICE for the license and attribution terms.

#include "window.hpp"
#include "android-install.hpp"
#include "desktop-theme.hpp"
#include "usb.hpp"
#include "virtual-display.hpp"
#include "monitor-layout.hpp"
#include "benchmark.hpp"
#include "wifi.hpp"

#include <qrencode.h>

#include <QApplication>
#include <QCheckBox>
#include <QClipboard>
#include <QCloseEvent>
#include <QComboBox>
#include <QDateTime>
#include <QDebug>
#include <QDesktopServices>
#include <QDialog>
#include <QElapsedTimer>
#include <optional>
#include <QFile>
#include <QFileInfo>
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
#include <QSpinBox>
#include <QLineEdit>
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

const std::array<QString, 3> methodNames{"USB accessory", "Wi-Fi", "ADB"};
const std::array<QString, 3> methodKeys{"usb", "wifi", "adb"};
const QStringList presetNames{"Custom", "Office", "Balanced", "Gaming", "Creative", "Max", "Power Saving"};
const QStringList qualityNames{"Auto", "Low Bandwidth", "Balanced", "High", "Maximum", "Custom"};
const QStringList timingNames{"Balanced", "Ultra Low Latency", "Smooth", "Adaptive"};

QString benchmarkTitle(const Profile& mode) {
    const auto& controls = mode.controls;
    const auto quality = controls.quality == "custom" ? QString("%1 Mbps").arg(controls.manual) :
        qualityNames.value(controls.qualityId(), "Previous quality");
    return QString("%1 · %2 FPS · %3 · %4").arg(resolutionById(mode.divisor).label)
        .arg(mode.fps).arg(quality, timingNames.at(controls.timingId()));
}

QString streamHealth(const Status& state) {
    if (state.idle) return "Eco mode · Repeating a still desktop at up to 10 FPS.";
    if (!state.pipeline) return "Update Android to see delivery details.";
    if (state.renderedFps < 0) return "Waiting for Android to confirm rendering.";
    if (state.diagnosis == "ok") return "Steady delivery";
    if (state.diagnosis == "static") return "Still desktop";
    if (state.diagnosis == "startup") return "Measuring delivery…";
    if (state.diagnosis == "encoding" || state.diagnosis == "copy")
        return "Encoding is slow. Try a hardware encoder or lower resolution.";
    if (state.diagnosis == "transport") return "Delivery is delayed. Try Low Bandwidth or check the connection.";
    if (state.diagnosis == "capture") return "Capture is running behind. Check the desktop refresh rate.";
    if (state.diagnosis == "decoding" || state.diagnosis == "backlog")
        return "Android is falling behind. Try a lower resolution or frame rate.";
    if (state.diagnosis == "uneven" || state.diagnosis == "presentation")
        return "Uneven presentation. Try Adaptive latency.";
    return "Delivery varies. Check Advanced statistics.";
}

QWidget* transportSelector(const QString& name, std::array<QPushButton*, 3>& buttons) {
    auto* selector = new QWidget;
    selector->setObjectName("selector");
    selector->setAccessibleName(name);
    selector->setMaximumWidth(384);
    auto* options = new QHBoxLayout(selector);
    options->setContentsMargins(4, 4, 4, 4);
    options->setSpacing(2);
    for (std::size_t i = 0; i < methodNames.size(); ++i) {
        auto* item = buttons[i] = button(methodNames[i], "transport");
        item->setCheckable(true);
        item->setAutoExclusive(true);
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
    QLabel *presetHint = nullptr, *qualityHint = nullptr, *encoder = nullptr, *profileStatus = nullptr;
    QLabel *fresh = nullptr, *rendered = nullptr, *delivery = nullptr;
    QWidget *edits = nullptr, *manualRow = nullptr;
    QComboBox *preset = nullptr, *quality = nullptr, *timing = nullptr, *profiles = nullptr;
    QSpinBox *bandwidth = nullptr, *manual = nullptr;
    Switch *eco = nullptr, *limit = nullptr;
    QPushButton *retryNative = nullptr;
    QComboBox* placement = nullptr;
    QPushButton* place = nullptr;
    QLabel* placementStatus = nullptr;
    QPushButton *benchmarkButton = nullptr, *recommend = nullptr;
    QLabel* benchmarkStatus = nullptr;
    struct Trial {
        Settings original;
        std::vector<Profile> candidates;
        std::string device;
        QElapsedTimer total, timer;
        std::uint64_t session = 0;
        std::size_t index = 0;
        unsigned received = 0;
        BenchmarkSample sample;
        QStringList results;
        double bestScore = -1e9;
    };
    std::optional<Trial> trial;
    std::optional<Profile> recommendation;
    std::string testedDevice;
    QString benchmarkReport;
    QVariantMap applied;
    QLabel *performanceState = nullptr, *sent = nullptr, *target = nullptr, *latency = nullptr, *mbps = nullptr, *activeTarget = nullptr;
    QLabel *displaySetup = nullptr;
    QLabel *healthIcon = nullptr, *health = nullptr, *healthDetail = nullptr, *healthComponents = nullptr, *healthError = nullptr;
    QLabel *checks = nullptr, *checkTime = nullptr, *sessionState = nullptr, *reportFeedback = nullptr, *usbSetupState = nullptr;
    QLabel *touchState = nullptr;
    unsigned panelRates = 0;
    QComboBox *encoderSelect = nullptr, *resolution = nullptr, *frameRate = nullptr, *devices = nullptr, *outputs = nullptr;
    QComboBox *touchMethod = nullptr;
    Switch *touchQuick = nullptr, *touchSettings = nullptr;
    QPushButton *start = nullptr, *pause = nullptr, *apply = nullptr, *theme = nullptr;
    QPushButton *copyReport = nullptr, *exportReport = nullptr;
    QPushButton *pair = nullptr, *refreshDevices = nullptr, *resetPairing = nullptr;
    QPushButton* installApk = nullptr;
    QDialog* pairingDialog = nullptr;
    QSystemTrayIcon* tray = nullptr;
    Qt::WindowStates trayWindowState = Qt::WindowNoState;
    std::array<QPushButton*, 4> nav{};
    std::array<QBoxLayout*, 8> settingRows{};
    std::array<QPushButton*, 3> methods{}, diagnosticMethods{};
    std::array<Graph*, 3> graphs{};
    QStackedWidget* stack = nullptr;
    QGridLayout* dashboard = nullptr;
    QBoxLayout* actions = nullptr;
    QVBoxLayout *body = nullptr, *hero = nullptr, *checkResults = nullptr;
    QWidget *errorDetails = nullptr, *touchOptions = nullptr, *wifiSettings = nullptr;
    Transport method = Transport::usb;
    QString themeChoice;
    QString lastReport;
    Status current;
    unsigned lastSample = 0;
    bool pending = false, expanded = false, columns = false, darkTheme = false, loadingProfile = false;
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
    Settings makeSettings() const;
    void connectHost(bool temporary = false);
    void benchmark();
    void startCandidate();
    void measure(const Status& status);
    void finishBenchmark(const QString& outcome);
    void selectMethod(Transport selected);
    QString methodName() const { return methodNames[static_cast<unsigned>(method)]; }
    QString profileKey(const QString& key) const {
        return method == Transport::usb ? key : methodKeys[static_cast<unsigned>(method)] + '/' + key;
    }
    void loadProfile();
    void showPairing();
    void update();
    void runChecks();
    void refreshOutputs();
    void arrangeDisplays();
    void previewPosition();
    void changed(bool custom = true);
    QVariantMap readEditor() const;
    void showProfile(const QVariantMap& values);
    void saveProfile();
    void choosePreset(int id);
    void refreshProfiles(const QString& name = {});
    void profileControls(QVBoxLayout* display);
    void setTouch(bool enabled);
};

Window::Ui::Ui(Window* owner) : window(owner), desktopTheme(gnomeSession(), [this] { systemThemeChanged(); }) {
    const auto savedMethod = std::ranges::find(methodKeys, prefs.value("transport", "usb").toString());
    if (savedMethod != methodKeys.end()) method = static_cast<Transport>(savedMethod - methodKeys.begin());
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
    auto* titleRow = new QHBoxLayout;
    titleRow->addWidget(pageTitle, 1);
    auto* guide = button("Connection guide");
    QObject::connect(guide, &QPushButton::clicked, window, [this] { showPage(2); runChecks(); });
    titleRow->addWidget(guide);
    body->addLayout(titleRow);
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

    methods[static_cast<unsigned>(method)]->setChecked(true);
    diagnosticMethods[static_cast<unsigned>(method)]->setChecked(true);
    loadProfile();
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

    if (prefs.value("usbAutoConnect", false).toBool() && outputs->currentIndex() >= 0)
        connectHost();
    else {
        host.pause(method);
        update();
    }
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
    connection->addWidget(transportSelector("Connection method", methods));
    for (unsigned i = 0; i < methods.size(); ++i)
        QObject::connect(methods[i], &QPushButton::clicked, window, [this, i] { selectMethod(static_cast<Transport>(i)); });
    actions->addLayout(connection, 1);

    auto* connectionActions = new QWidget;
    auto* buttons = new QHBoxLayout(connectionActions);
    buttons->setContentsMargins(0, 0, 0, 0);
    start = button("Connect", "primary");
    pause = button("Pause auto-connect", "danger");
    pair = button("Pair Android", "primary");
    retryNative = button("Try Native at 60 FPS");
    retryNative->hide();
    QObject::connect(retryNative, &QPushButton::clicked, window, [this] { connectHost(true); });
    QObject::connect(start, &QPushButton::clicked, window, [this] { connectHost(); });
    QObject::connect(pair, &QPushButton::clicked, window, [this] { showPairing(); });
    QObject::connect(pause, &QPushButton::clicked, window, [this] {
        prefs.setValue("usbAutoConnect", false);
        host.pause(method);
        update();
    });
    buttons->addWidget(start);
    buttons->addWidget(pair);
    buttons->addWidget(pause);
    buttons->addWidget(retryNative);
    actions->addWidget(connectionActions, 0, Qt::AlignBottom | Qt::AlignRight);
    hero->addLayout(actions);

    auto* details = expand(hero, "Device details");
    devices = new ComboBox;
    devices->setAccessibleName("Connected Android device");
    details->addWidget(devices);
    usbId = label({}, "description", true);
    details->addWidget(usbId);
    refreshDevices = button("Refresh devices");
    details->addWidget(refreshDevices, 0, Qt::AlignLeft);
    QObject::connect(refreshDevices, &QPushButton::clicked, window, [this] { scan(); });
    QObject::connect(devices, QOverload<int>::of(&QComboBox::activated), window, [this] {
        prefs.setValue(profileKey("port"), devices->currentData());
        scan();
        if (current.phase != Phase::paused) connectHost();
    });

    dashboard = new QGridLayout;
    dashboard->setSpacing(16);
    layout->addLayout(dashboard);
    auto* display = card(nullptr);
    displayCard = display->parentWidget();
    display->addWidget(label("Display settings", "sectionTitle"));
    display->addWidget(label("Quick Preset", "description"));
    preset = new ComboBox;
    preset->setAccessibleName("Quick Preset");
    preset->addItems(presetNames);
    display->addWidget(preset);
    presetHint = label({}, "description", true);
    display->addWidget(presetHint);
    auto* selections = new QGridLayout;
    selections->setColumnStretch(0, 3);
    selections->setColumnStretch(1, 2);
    selections->setHorizontalSpacing(12);
    selections->addWidget(label("Resolution", "description"), 0, 0);
    selections->addWidget(label("Frame rate", "description"), 0, 1);
    resolution = new ComboBox;
    resolution->setAccessibleName("Resolution");
    for (const auto& item : resolutions)
        resolution->addItem(item.label, static_cast<int>(item.id));
    resolution->setCurrentIndex(std::max(0, resolution->findData(prefs.value("divisor", 1))));
    frameRate = new ComboBox;
    frameRate->setAccessibleName("Target frame rate");
    frameRate->addItem("Auto", 0);
    for (auto rate : streamRates) frameRate->addItem(QString("%1 FPS").arg(rate), static_cast<int>(rate));
    frameRate->setCurrentIndex(std::max(0, frameRate->findData(prefs.value("fps", 60))));
    selections->addWidget(resolution, 1, 0);
    selections->addWidget(frameRate, 1, 1);
    display->addLayout(selections);

    auto addCombo = [&](QVBoxLayout* parent, const QString& title, const QStringList& items) {
        parent->addWidget(label(title, "description"));
        auto* control = new ComboBox;
        control->setAccessibleName(title);
        control->addItems(items);
        parent->addWidget(control);
        return control;
    };
    auto addSwitch = [&](QVBoxLayout* parent, const QString& title) {
        auto* fields = new QHBoxLayout;
        fields->addWidget(label(title, "description"), 1);
        auto* toggle = new Switch;
        toggle->setAccessibleName(title);
        fields->addWidget(toggle);
        parent->addLayout(fields);
        return toggle;
    };
    auto bitrate = [&](const QString& title) {
        auto* spin = new QSpinBox;
        spin->setRange(3, 120);
        spin->setSuffix(" Mbps");
        spin->setAccessibleName(title);
        return spin;
    };
    quality = addCombo(display, "Streaming Quality", qualityNames);
    manualRow = new QWidget;
    auto* manualLayout = new QHBoxLayout(manualRow);
    manualLayout->setContentsMargins(0, 0, 0, 0);
    manualLayout->addWidget(label("Target bitrate", "description"), 1);
    manual = bitrate("Target bitrate");
    manualLayout->addWidget(manual);
    display->addWidget(manualRow);
    qualityHint = label({}, "description", true);
    display->addWidget(qualityHint);
    touchQuick = addSwitch(display, "Touch input");
    touchQuick->setChecked(prefs.value("touch", false).toBool());
    QObject::connect(touchQuick, &QCheckBox::clicked, window, [this](bool enabled) { setTouch(enabled); });
    edits = new QWidget;
    auto* editButtons = new QHBoxLayout(edits);
    editButtons->setContentsMargins(0, 0, 0, 0);
    apply = button("Apply changes", "primary");
    auto* discard = button("Discard");
    editButtons->addWidget(apply);
    editButtons->addWidget(discard);
    editButtons->addStretch();
    display->addWidget(edits);
    QObject::connect(apply, &QPushButton::clicked, window, [this] {
        saveProfile();
        if (current.phase != Phase::paused) connectHost();
        else update();
    });
    QObject::connect(discard, &QPushButton::clicked, window, [this] {
        showProfile(applied);
        pending = false;
        update();
    });
    QObject::connect(preset, QOverload<int>::of(&QComboBox::activated), window, [this](int id) { choosePreset(id); });
    display->addSpacing(6);
    line(display);
    auto* management = expand(display, "Display management");
    placement = addCombo(management, "Extend desktop", {"Right", "Left", "Above", "Below"});
    place = button("Apply position");
    management->addWidget(place, 0, Qt::AlignLeft);
    placementStatus = label({}, "description", true);
    management->addWidget(placementStatus);
    QObject::connect(place, &QPushButton::clicked, window, [this] { previewPosition(); });
    auto* manage = button("Linux display settings");
    management->addWidget(manage, 0, Qt::AlignLeft);
    QObject::connect(manage, &QPushButton::clicked, window, [this] { showPage(1); outputs->setFocus(); });
    profileControls(display);
    line(display);
    auto* advanced = expand(display, "Advanced display settings");
    timing = addCombo(advanced, "Latency mode", timingNames);
    eco = addSwitch(advanced, "Eco mode");
    advanced->addWidget(label("Send fewer repeated frames when the desktop is still.", "description", true));
    limit = addSwitch(advanced, "Limit bitrate");
    bandwidth = bitrate("Bitrate limit");
    advanced->addWidget(bandwidth);
    advanced->addWidget(label("HEVC encoder", "description"));
    encoderSelect = new ComboBox;
    encoderSelect->setAccessibleName("HEVC encoder");
    for (const auto choice : {EncoderChoice::automatic, EncoderChoice::nvencFast, EncoderChoice::nvencQuality,
                              EncoderChoice::vaapi, EncoderChoice::x265})
        encoderSelect->addItem(q(encoderLabel(choice)), q(encoderKey(choice)));
    encoderSelect->setCurrentIndex(std::max(0, encoderSelect->findData(prefs.value("encoder", "auto"))));
    advanced->addWidget(encoderSelect);
    for (auto* combo : {resolution, frameRate, quality, timing, encoderSelect})
        QObject::connect(combo, QOverload<int>::of(&QComboBox::activated), window, [this] { changed(); });
    for (auto* spin : {manual, bandwidth})
        QObject::connect(spin, QOverload<int>::of(&QSpinBox::valueChanged), window, [this] { changed(); });
    for (auto* toggle : {eco, limit})
        QObject::connect(toggle, &QCheckBox::clicked, window, [this] { changed(); });
    encoder = label("No active encoder", "description", true);
    advanced->addWidget(encoder);
    display->addStretch();

    auto* performance = card(nullptr);
    performanceCard = performance->parentWidget();
    auto* perfHeading = new QHBoxLayout;
    perfHeading->addWidget(label("Performance", "sectionTitle"), 1);
    performanceState = label("No active stream", "metricLabel");
    perfHeading->addWidget(performanceState);
    performance->addLayout(perfHeading);
    auto* labels = new QHBoxLayout;
    labels->addWidget(label("Frames per second", "metricLabel"), 1);
    target = label("Target — FPS", "metricLabel");
    labels->addWidget(target);
    performance->addLayout(labels);
    auto* rates = new QHBoxLayout;
    auto rateColumn = [&](const char* name, QLabel*& value) {
        auto* fields = new QVBoxLayout;
        fields->addWidget(label(name, "metricLabel"));
        value = label("—", "metric");
        value->setAccessibleName(name);
        fields->addWidget(value);
        rates->addLayout(fields, 1);
    };
    rateColumn("Fresh", fresh);
    rateColumn("Sent", sent);
    rateColumn("Rendered", rendered);
    performance->addLayout(rates);
    graphs[0] = new Graph(180);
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
    metric(1, "Latency", "ms", 200, latency);
    latency->setToolTip("Render round trip confirmed by Android. See Advanced statistics for encode latency.");
    metric(2, "Video throughput", "Mbps", 144, mbps);
    performance->addLayout(metrics);
    performance->addStretch();
    line(performance);
    delivery = label({}, "description", true);
    performance->addWidget(delivery);
    auto* bench = expand(performance, "Benchmark");
    bench->addWidget(label("Compare temporary modes for up to a minute. Keep motion on the Android display. The original settings return afterward.", "description", true));
    benchmarkButton = button("Run benchmark");
    bench->addWidget(benchmarkButton, 0, Qt::AlignLeft);
    benchmarkStatus = label({}, "description", true);
    bench->addWidget(benchmarkStatus);
    recommend = button("Use recommendation");
    recommend->hide();
    bench->addWidget(recommend, 0, Qt::AlignLeft);
    QObject::connect(benchmarkButton, &QPushButton::clicked, window, [this] { benchmark(); });
    QObject::connect(recommend, &QPushButton::clicked, window, [this] {
        if (!recommendation || trial || current.device != testedDevice) return;
        const auto& mode = *recommendation;
        auto next = applied;
        next["divisor"] = static_cast<int>(mode.divisor);
        next["fps"] = static_cast<int>(mode.fps);
        next["eco"] = mode.controls.eco;
        next["timing"] = static_cast<int>(mode.controls.timingId());
        next["streamQuality"] = static_cast<int>(mode.controls.qualityId());
        next["manual"] = static_cast<int>(mode.controls.manual);
        showProfile(next);
        changed();
    });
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
    wifiSettings = new QWidget;
    connection->addWidget(wifiSettings);
    auto* wifi = new QVBoxLayout(wifiSettings);
    wifi->setContentsMargins(0, 0, 0, 0);
    resetPairing = button("Reset pairing", "danger");
    settingRows[5] = row(wifi, "Wi-Fi pairing", "Require Android devices to scan a new pairing code.", resetPairing);
    QObject::connect(resetPairing, &QPushButton::clicked, window, [this] {
        QMessageBox confirm(QMessageBox::Question, "Reset Wi-Fi pairing?",
            "This ends the current Wi-Fi connection and revokes previous pairing codes.", QMessageBox::Cancel, window);
        confirm.setObjectName("streamClose");
        auto* reset = confirm.addButton("Reset pairing", QMessageBox::DestructiveRole);
        confirm.exec();
        if (confirm.clickedButton() == reset) {
            host.resetWifiPairing();
            update();
        }
    });

    auto* android = card(layout);
    android->addWidget(label("Install on Android", "sectionTitle"));
    auto* showApk = button("Show Android APK");
    auto* apkStatus = label({}, "settingStatus", true);
    apkStatus->hide();
    settingRows[6] = row(android, "Android app " ADDI_APK_VERSION,
        "Copy addiDisplay.apk to Android and open it on the device.", showApk, apkStatus);
    QObject::connect(showApk, &QPushButton::clicked, window, [apkStatus] {
        const auto path = bundledApk();
        apkStatus->show();
        if (!validApk(path)) {
            apkStatus->setText("APK missing or changed. Extract the full package or reinstall addiDisplay.");
            return;
        }
        apkStatus->setText(path);
        apkStatus->setTextInteractionFlags(Qt::TextSelectableByMouse);
        QDesktopServices::openUrl(QUrl::fromLocalFile(QFileInfo(path).absolutePath()));
    });
    installApk = button("Install via ADB");
    settingRows[7] = row(android, "USB debugging", "Pause auto-connect and authorize this computer on Android. "
        "Requires Android Platform Tools.", installApk);
    QObject::connect(installApk, &QPushButton::clicked, window, [this] {
        if (host.status().phase == Phase::paused && !trial) showAndroidInstaller(window, bundledApk());
    });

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
        if (current.phase != Phase::paused) connectHost();
    });

    auto* input = card(layout);
    input->addWidget(label("Touch input", "sectionTitle"));
    touchSettings = new Switch;
    touchSettings->setAccessibleName("Enable touch input");
    touchSettings->setChecked(touchQuick->isChecked());
    settingRows[3] = row(input, "Enable touch input", "Allow Android to control the virtual display and switch touch modes. Changing this permission restarts the stream.", touchSettings);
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
        const auto mode = touchMethod->currentData() == "native" ? TouchMode::native : TouchMode::pointer;
        if (touchSettings->isChecked() && current.phase != Phase::paused && !host.switchTouch(mode)) connectHost();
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
    healthIcon = label("●", "healthIcon");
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
    diagnostics->addWidget(transportSelector("Diagnostic connection method", diagnosticMethods));
    for (unsigned i = 0; i < diagnosticMethods.size(); ++i)
        QObject::connect(diagnosticMethods[i], &QPushButton::clicked, window, [this, i] { selectMethod(static_cast<Transport>(i)); });
    auto* buttons = new QHBoxLayout;
    auto* run = button("Run checks", "primary");
    auto* setup = button("Go to connection setup");
    buttons->addWidget(run);
    buttons->addWidget(setup);
    buttons->addStretch();
    diagnostics->addSpacing(4);
    diagnostics->addLayout(buttons);
    diagnostics->addSpacing(4);
    checks = label("Run checks for the selected connection, the display session and the video stream.", "description", true);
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
        const auto data = QJsonDocument(QJsonObject{{"connection", methodName()},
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
    about->addWidget(label("addiDisplay by AndiArvy"));
    about->addWidget(label("Copyright © 2026 AndiArvy. GNU GPL v3 only. No warranty. "
                           "See LICENSE for the addiDisplay terms and THIRD-PARTY.md for dependency notices.", "description", true));
    about->addSpacing(12);
    about->addWidget(label("Extend your Linux desktop to Android over USB accessory, ADB or encrypted Wi-Fi.", nullptr, true));
    about->addWidget(label("Enable touch under Settings → Touch input. Enable the FPS overlay in Android Settings.", "description", true));
    about->addSpacing(8);
    about->addWidget(label("Minimize to the system tray to keep streaming. Closing during a stream asks what to do.", "description", true));
    auto* support = card(layout);
    support->addWidget(label("Developer and support", "sectionTitle"));
    auto* github = button("AndiArvy on GitHub");
    auto* sponsor = button("Support on GitHub", "primary");
    auto* coffee = button("Ko-fi");
    QObject::connect(coffee, &QPushButton::clicked, window, [] {
        QDesktopServices::openUrl(QUrl("https://ko-fi.com/andiarvy"));
    });
    auto* links = new QHBoxLayout;
    links->addWidget(github);
    links->addWidget(sponsor);
    links->addWidget(coffee);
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
      QPushButton, QComboBox, QSpinBox, QLineEdit { background: @ControlBg; border: 1px solid transparent; border-radius: 8px; padding: 8px 11px; }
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
      QSpinBox:focus, QLineEdit:focus { border-color: @Accent; }
      QComboBox:editable QLineEdit { padding: 0; }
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
    limit->appearance(colors);
    eco->appearance(colors);
    sent->setStyleSheet("color: " + colors["Accent"]);
    rendered->setStyleSheet("color: " + colors["Success"]);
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
    const bool wideCards = width >= 1020;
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
    actions->setDirection(width >= 1020 ? QBoxLayout::LeftToRight : QBoxLayout::TopToBottom);
    const bool compactSettings = width < 760;
    for (auto* setting : settingRows) {
        setting->setDirection(compactSettings ? QBoxLayout::TopToBottom : QBoxLayout::LeftToRight);
        setting->setAlignment(setting->itemAt(1)->widget(), compactSettings ? Qt::AlignLeft : Qt::AlignVCenter);
    }
}

void Window::Ui::previewPosition() {
    const auto session = host.status();
    if (session.connector.empty() || session.phase != Phase::streaming) return;
    try {
        LayoutPreview preview(session.connector, static_cast<Position>(placement->currentIndex()));
        QMessageBox dialog(QMessageBox::Question, "Keep this display position?", "Keep this display position?",
                           QMessageBox::NoButton, window);
        dialog.setObjectName("streamClose");
        auto* keep = dialog.addButton("Keep changes", QMessageBox::AcceptRole);
        auto* undo = dialog.addButton("Revert", QMessageBox::RejectRole);
        dialog.setEscapeButton(undo);
        dialog.setDefaultButton(undo);
        int remaining = 15;
        dialog.setInformativeText("Reverting in 15 seconds.");
        QTimer timer;
        QObject::connect(&timer, &QTimer::timeout, &dialog, [&] {
            if (--remaining <= 0 || host.status().session != session.session) dialog.reject();
            else dialog.setInformativeText(QString("Reverting in %1 seconds.").arg(remaining));
        });
        timer.start(1000);
        dialog.exec();
        if (dialog.clickedButton() == keep && host.status().session == session.session) {
            preview.keep();
            placementStatus->setText("Position kept for this session.");
        } else {
            preview.revert();
            placementStatus->setText("Position preview ended.");
        }
    } catch (const std::exception& error) {
        placementStatus->setText(q(error.what()) + " Use Arrange displays to adjust the layout.");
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
        displaySetup->setText("The GNOME Wayland display appears in system settings while streaming is active.");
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
    devices->setVisible(method != Transport::wifi);
    refreshDevices->setVisible(method == Transport::usb);
    if (method == Transport::wifi) {
        const auto addresses = wifiAddresses();
        QStringList local;
        for (const auto& address : addresses) local << q(address);
        usbId->setText(local.isEmpty() ? "Connect this PC to the same local network as Android." :
                                       "Local IPv4 addresses · " + local.join(", "));
        return;
    }
    if (method == Transport::adb) {
        const auto list = host.adbStatus();
        const auto selected = prefs.value(profileKey("port")).toString();
        const auto previous = devices->currentData().toString();
        const QString automatic = "Automatic (one authorized device)";
        QStringList names{automatic};
        for (const auto& item : list.devices) names << QString("%1 · %2 (%3)").arg(q(item.name), q(item.serial), q(item.state));
        const bool missing = !selected.isEmpty() && std::ranges::none_of(list.devices, [&](const auto& item) {
            return q(item.serial) == selected;
        });
        if (missing) names << selected + " · Disconnected";
        QStringList old;
        for (int i = 0; i < devices->count(); ++i) old << devices->itemText(i);
        if (names != old || previous != selected) {
            devices->clear();
            devices->addItem(automatic, QString{});
            for (std::size_t i = 0; i < list.devices.size(); ++i) devices->addItem(names[i + 1], q(list.devices[i].serial));
            if (missing) devices->addItem(names.back(), selected);
            devices->setCurrentIndex(std::max(0, devices->findData(selected)));
        }
        usbId->setText(list.error.empty() ? "Enable USB debugging and authorize this PC on Android." : q(list.error));
        return;
    }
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

QVariantMap Window::Ui::readEditor() const {
    return {{"divisor", resolution->currentData()}, {"fps", frameRate->currentData()},
            {"preset", preset->currentIndex()}, {"streamQuality", quality->currentIndex()},
            {"timing", timing->currentIndex()}, {"eco", eco->isChecked()},
            {"limit", limit->isChecked()}, {"bandwidth", bandwidth->value()},
            {"manual", manual->value()}, {"encoder", encoderSelect->currentData()}};
}

void Window::Ui::showProfile(const QVariantMap& values) {
    const QScopedValueRollback<bool> loading(loadingProfile, true);
    resolution->setCurrentIndex(std::max(0, resolution->findData(values.value("divisor", 1))));
    const int rate = frameRate->findData(values.value("fps", 60));
    frameRate->setCurrentIndex(rate >= 0 ? rate : 0);
    preset->setCurrentIndex(std::clamp(values.value("preset").toInt(), 0, preset->count() - 1));
    quality->setCurrentIndex(std::clamp(values.value("streamQuality").toInt(), 0, quality->count() - 1));
    timing->setCurrentIndex(std::clamp(values.value("timing").toInt(), 0, timing->count() - 1));
    eco->setChecked(values.value("eco").toBool());
    limit->setChecked(values.value("limit").toBool());
    bandwidth->setValue(values.value("bandwidth", 120).toInt());
    manual->setValue(values.value("manual", 40).toInt());
    encoderSelect->setCurrentIndex(std::max(0, encoderSelect->findData(values.value("encoder", "auto"))));
}

void Window::Ui::loadProfile() {
    QVariantMap saved;
    for (const auto& key : readEditor().keys())
        if (prefs.contains(profileKey(key))) saved.insert(key, prefs.value(profileKey(key)));
    // Keep old percentage profiles resolution-dependent until Android negotiates a mode.
    if (quality->count() > qualityNames.size()) quality->removeItem(qualityNames.size());
    if (prefs.contains(profileKey("quality"))) {
        quality->addItem("Previous quality · " + prefs.value(profileKey("quality")).toString() + "%");
        if (!saved.contains("streamQuality")) {
            saved["streamQuality"] = qualityNames.size();
            saved["limit"] = saved.value("bandwidth", 120).toInt() < 120;
        }
    }
    showProfile(saved);
    applied = readEditor();
    pending = false;
    refreshProfiles();
    profileStatus->clear();
    recommendation.reset();
    benchmarkReport.clear();
    testedDevice.clear();
}

void Window::Ui::saveProfile() {
    applied = readEditor();
    for (auto it = applied.cbegin(); it != applied.cend(); ++it) prefs.setValue(profileKey(it.key()), it.value());
    pending = false;
}

void Window::Ui::choosePreset(int id) {
    if (id) {
        Profile selected;
        selected.selectPreset(id);
        auto values = readEditor();
        values["divisor"] = static_cast<int>(selected.divisor);
        int fps = static_cast<int>(selected.fps);
        while (fps > 60 && frameRate->findData(fps) < 0) fps -= 30;
        values["fps"] = fps;
        values["streamQuality"] = static_cast<int>(selected.controls.qualityId());
        values["timing"] = static_cast<int>(selected.controls.timingId());
        values["eco"] = selected.controls.eco;
        showProfile(values);
    }
    changed(false);
}

void Window::Ui::refreshProfiles(const QString& name) {
    profiles->clear();
    const auto saved = prefs.value(profileKey("namedProfiles")).toMap();
    profiles->addItems(saved.keys());
    profiles->setEditText(name);
}

void Window::Ui::profileControls(QVBoxLayout* display) {
    auto* tools = expand(display, "Device profiles");
    profiles = new ComboBox;
    profiles->setEditable(true);
    profiles->setInsertPolicy(QComboBox::NoInsert);
    profiles->setAccessibleName("Profile name");
    profiles->lineEdit()->setMaxLength(40);
    profiles->lineEdit()->setPlaceholderText("Name this display profile");
    tools->addWidget(profiles);
    auto* actions = new QHBoxLayout;
    auto* save = button("Save profile");
    auto* load = button("Load");
    auto* remove = button("Delete");
    for (auto* item : {save, load, remove}) actions->addWidget(item);
    tools->addLayout(actions);
    profileStatus = label({}, "description", true);
    tools->addWidget(profileStatus);
    QObject::connect(save, &QPushButton::clicked, window, [this] {
        const auto name = profiles->currentText().trimmed();
        if (name.isEmpty()) {
            profileStatus->setText("Enter a profile name first.");
            return;
        }
        const auto key = profileKey("namedProfiles");
        auto saved = prefs.value(key).toMap();
        saved.insert(name, readEditor());
        prefs.setValue(key, saved);
        prefs.sync();
        refreshProfiles(name);
        profileStatus->setText(prefs.status() == QSettings::NoError ?
            "Saved for " + methodName() + "." : "Could not save this profile.");
    });
    QObject::connect(load, &QPushButton::clicked, window, [this] {
        const auto saved = prefs.value(profileKey("namedProfiles")).toMap();
        const auto name = profiles->currentText().trimmed();
        if (!saved.contains(name)) {
            profileStatus->setText("Choose a saved profile.");
            return;
        }
        showProfile(saved.value(name).toMap());
        changed(false);
        profileStatus->setText(pending ? "Profile loaded. Select Apply changes to restart." : "Profile loaded.");
    });
    QObject::connect(remove, &QPushButton::clicked, window, [this] {
        const auto key = profileKey("namedProfiles");
        auto saved = prefs.value(key).toMap();
        if (!saved.remove(profiles->currentText().trimmed())) {
            profileStatus->setText("Choose a saved profile.");
            return;
        }
        prefs.setValue(key, saved);
        refreshProfiles();
        profileStatus->setText("Profile deleted. The current display settings are unchanged.");
    });
}

void Window::Ui::selectMethod(Transport selected) {
    const auto index = static_cast<unsigned>(method);
    const auto status = host.status();
    if (trial || selected == method || status.phase == Phase::streaming || status.resettingWifi) {
        methods[index]->setChecked(true);
        diagnosticMethods[index]->setChecked(true);
        return;
    }
    method = selected;
    const auto next = static_cast<unsigned>(selected);
    prefs.setValue("transport", methodKeys[next]);
    methods[next]->setChecked(true);
    diagnosticMethods[next]->setChecked(true);
    loadProfile();
    scan();
    while (auto* item = checkResults->takeAt(0)) {
        delete item->widget();
        delete item;
    }
    lastReport.clear();
    checkTime->hide();
    reportFeedback->hide();
    copyReport->setEnabled(false);
    exportReport->setEnabled(false);
    healthComponents->hide();
    checks->setText("Run checks for the selected connection, the display session and the video stream.");
    pending = false;
    if (host.status().phase == Phase::paused) {
        host.pause(method);
        update();
    } else connectHost();
}

void Window::Ui::showPairing() {
    QDialog dialog(window);
    dialog.setWindowTitle("Pair Android over Wi-Fi");
    dialog.setObjectName("streamClose");
    auto* content = new QVBoxLayout(&dialog);
    content->addWidget(label("On Android, select Wi-Fi, then scan this QR code or paste the pairing code.", "description", true));
    auto* addresses = new ComboBox;
    addresses->setAccessibleName("PC IPv4 address");
    content->addWidget(addresses);
    auto* qr = label({});
    qr->setAlignment(Qt::AlignCenter);
    qr->setAccessibleName("Wi-Fi pairing QR code");
    content->addWidget(qr);
    auto* feedback = label({}, "description", true);
    content->addWidget(feedback);
    auto* actions = new QHBoxLayout;
    content->addLayout(actions);
    auto* refresh = button("Refresh addresses");
    auto* copy = button("Copy pairing code", "primary");
    auto* done = button("Close");
    actions->addWidget(refresh);
    actions->addWidget(copy);
    actions->addWidget(done);

    std::string code;
    auto render = [&] {
        code = host.wifiPairingCode(addresses->currentText().toStdString());
        copy->setEnabled(!code.empty());
        qr->clear();
        if (code.empty()) {
            feedback->setText("Connect this PC to Android’s local network and refresh the addresses.");
            return;
        }
        const std::unique_ptr<QRcode, decltype(&QRcode_free)> data(
            QRcode_encodeString8bit(code.c_str(), 0, QR_ECLEVEL_M), QRcode_free);
        if (!data) {
            feedback->setText("QR generation failed. Copy the pairing code instead.");
            return;
        }
        constexpr int scale = 5, margin = 4;
        const int side = (data->width + 2 * margin) * scale;
        QPixmap image(side, side);
        image.fill(Qt::white);
        QPainter painter(&image);
        for (int y = 0; y < data->width; ++y)
            for (int x = 0; x < data->width; ++x)
                if (data->data[y * data->width + x] & 1)
                    painter.fillRect((x + margin) * scale, (y + margin) * scale, scale, scale, Qt::black);
        painter.end();
        qr->setPixmap(image);
        feedback->setText("Choose the PC address on the same network as Android. Keep the pairing code private.");
    };
    auto refreshAddresses = [&] {
        const auto previous = addresses->currentText();
        addresses->clear();
        for (const auto& address : wifiAddresses()) addresses->addItem(q(address));
        if (addresses->findText(previous) >= 0) addresses->setCurrentText(previous);
        render();
    };
    QObject::connect(addresses, QOverload<int>::of(&QComboBox::activated), &dialog, render);
    QObject::connect(refresh, &QPushButton::clicked, &dialog, refreshAddresses);
    QObject::connect(done, &QPushButton::clicked, &dialog, &QDialog::accept);
    QObject::connect(copy, &QPushButton::clicked, &dialog, [&] {
        QApplication::clipboard()->setText(q(code));
        feedback->setText("Pairing code copied.");
    });
    refreshAddresses();
    const QScopedValueRollback<QDialog*> opened(pairingDialog, &dialog);
    dialog.exec();
}

Settings Window::Ui::makeSettings() const {
    Settings settings;
    settings.transport = method;
    settings.port = devices->currentData().toString().toStdString();
    settings.output = outputs->currentData().toString().toStdString();
    settings.divisor = applied.value("divisor").toUInt();
    settings.fps = applied.value("fps").toUInt();
    auto& controls = settings.controls;
    controls.preset = applied.value("preset").toUInt();
    controls.timing = DisplayControls::timings.at(applied.value("timing").toUInt());
    controls.eco = applied.value("eco").toBool();
    const unsigned qualityId = applied.value("streamQuality").toUInt();
    controls.quality = qualityId < DisplayControls::qualities.size() ? DisplayControls::qualities[qualityId] : "legacy";
    controls.cap = applied.value("limit").toBool() ? applied.value("bandwidth").toUInt() : 120;
    controls.manual = applied.value("manual").toUInt();
    settings.legacy = {std::clamp(prefs.value(profileKey("quality"), 33).toUInt(), 1u, 100u), controls.cap};
    settings.encoder = encoderChoice(applied.value("encoder").toString().toStdString());
    settings.touch = touchSettings->isChecked();
    settings.touchMode = touchMethod->currentData() == "native" ? TouchMode::native : TouchMode::pointer;
    return settings;
}

void Window::Ui::connectHost(bool temporary) {
    if (trial || host.status().resettingWifi) return;
    prefs.setValue("usbAutoConnect", true);
    auto settings = makeSettings();
    if (temporary) {
        settings.selectPreset(0);
        settings.divisor = 1;
        settings.fps = 60;
        settings.temporary = true;
        settings.encoder = EncoderChoice::automatic;
    }
    host.start(std::move(settings));
    update();
}

void Window::Ui::benchmark() {
    if (trial) {
        finishBenchmark("Benchmark cancelled.");
        return;
    }
    if (pending || !current.pipeline || !current.temporarySupported || current.temporary ||
        current.phase != Phase::streaming || current.renderedFps <= 0) return;
    auto& run = trial.emplace();
    run.original = makeSettings();
    if (!current.port.empty()) run.original.port = current.port;
    run.device = current.device;
    run.candidates = benchmarkCandidates(run.original, current.mode);
    run.total.start();
    testedDevice = current.device;
    recommendation.reset();
    benchmarkReport.clear();
    startCandidate();
}

void Window::Ui::startCandidate() {
    auto& run = *trial;
    auto candidate = run.original;
    static_cast<Profile&>(candidate) = run.candidates.at(run.index);
    run.session = 0;
    run.received = 0;
    run.sample = {};
    run.timer.start();
    host.start(std::move(candidate));
}

void Window::Ui::measure(const Status& state) {
    auto& run = *trial;
    const auto& mode = run.candidates.at(run.index);
    const auto title = benchmarkTitle(mode);
    benchmarkStatus->setText(QString("Testing %1 of %2 · %3\n%4 of 8 samples")
        .arg(run.index + 1).arg(run.candidates.size()).arg(title).arg(run.sample.windows));
    if (run.total.elapsed() > 60000) return finishBenchmark("Time limit reached.");
    if (state.phase == Phase::error || run.timer.elapsed() > 16000)
        return finishBenchmark("Could not complete " + title + ". Check the connection.");
    if (state.phase != Phase::streaming) return;
    if (state.device != run.device || !state.pipeline || !state.temporary ||
        (run.session && run.session != state.session))
        return finishBenchmark("Receiver or session changed.");
    run.session = state.session;
    if (state.mode.divisor != mode.divisor || state.mode.fps != mode.fps) {
        run.results << title + " · Receiver selected another mode.";
    } else {
        if (state.feedbackCount == run.received) return;
        if (state.feedbackCount != ++run.received || state.feedback.preset != mode.controls.timingId())
            return finishBenchmark("Feedback changed. Select Follow PC on Android and retry.");
        try {
            if (!run.sample.accept(mode.fps, state.feedback, state.renderUs, state.newDrops, state.missed)) return;
        } catch (const std::exception& error) {
            return finishBenchmark(q(error.what()));
        }
        const auto& sample = run.sample;
        const bool stable = sample.stable(mode.fps);
        run.results << QString("%1 · %2\n%3 FPS rendered · p99 %4 ms · %5 ms round trip · %6 drops · %7 gaps")
            .arg(title, stable ? "Stable" : "Unstable").arg(sample.rendered, 0, 'f', 1)
            .arg(sample.p99Ms, 0, 'f', 1).arg(sample.roundTripMs, 0, 'f', 1)
            .arg(sample.dropped).arg(sample.missed);
        const auto score = sample.score(mode.fps, mode.divisor);
        if (stable && score > run.bestScore) {
            run.bestScore = score;
            recommendation = mode;
        }
    }
    if (++run.index < run.candidates.size()) return startCandidate();
    finishBenchmark({});
}

void Window::Ui::finishBenchmark(const QString& outcome) {
    if (!outcome.isEmpty()) recommendation.reset();
    QString message = outcome;
    if (recommendation) {
        message = "Recommended · " + benchmarkTitle(*recommendation);
    } else if (message.isEmpty()) {
        message = "No stable mode found. Keep your current settings.";
    }
    benchmarkReport = message + "\n" + trial->results.join("\n");
    host.start(trial->original);
    trial.reset();
}

void Window::Ui::changed(bool custom) {
    if (loadingProfile) return;
    if (custom) preset->setCurrentIndex(0);
    pending = readEditor() != applied;
    if (current.phase == Phase::paused) saveProfile();
    update();
}

void Window::Ui::setTouch(bool enabled) {
    if (enabled && touchSettings->isChecked() && host.switchTouch(
        touchMethod->currentData() == "native" ? TouchMode::native : TouchMode::pointer)) return;
    touchQuick->setChecked(enabled);
    touchSettings->setChecked(enabled);
    prefs.setValue("touch", enabled);
    if (current.phase != Phase::paused) connectHost();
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
    if (next.mode.rateMask != panelRates) {
        panelRates = next.mode.rateMask;
        const auto previous = frameRate->currentData();
        frameRate->clear();
        frameRate->addItem("Auto", 0);
        for (unsigned i = 0; i < std::size(streamRates); ++i) {
            if (panelRates && i && !(panelRates & (1u << (i-1)))) continue;
            frameRate->addItem(QString("%1 FPS").arg(streamRates[i]), static_cast<int>(streamRates[i]));
        }
        const int index = frameRate->findData(previous);
        frameRate->setCurrentIndex(index >= 0 ? index : std::max(0, frameRate->findData(static_cast<int>(next.mode.fps))));
    }
    if (next.mode.nativeWidth || current.mode.nativeWidth) {
        for (int i = 0; i < resolution->count(); ++i) {
            const auto divisor = resolution->itemData(i).toUInt();
            if (!next.mode.nativeWidth) {
                resolution->setItemText(i, resolutionById(divisor).label);
                continue;
            }
            const auto [width, height] = streamSize(next.mode.nativeWidth, next.mode.nativeHeight, divisor);
            auto description = QString("%1 (%2 × %3)").arg(resolutionById(divisor).label).arg(width).arg(height);
            if (width > next.mode.nativeWidth || height > next.mode.nativeHeight) description += " · Above native";
            if (resolution->itemText(i) != description) resolution->setItemText(i, description);
        }
    }
    if (live && next.session != current.session && !pending && !next.temporary && !trial) {
        auto confirmed = applied;
        confirmed["divisor"] = static_cast<int>(next.mode.divisor);
        confirmed["fps"] = next.automatic ? 0 : static_cast<int>(next.mode.fps);
        confirmed["preset"] = static_cast<int>(next.controls.preset);
        confirmed["streamQuality"] = static_cast<int>(next.controls.qualityId());
        confirmed["manual"] = static_cast<int>(next.controls.manual);
        confirmed["timing"] = static_cast<int>(next.controls.timingId());
        confirmed["eco"] = next.controls.eco;
        if (next.controls.cap != (applied["limit"].toBool() ? applied["bandwidth"].toUInt() : 120u)) {
            confirmed["limit"] = next.controls.cap < 120;
            confirmed["bandwidth"] = static_cast<int>(next.controls.cap);
        }
        showProfile(confirmed);
        // A receiver fallback is valid for this session, not a permanent edit.
        applied = readEditor();
    }
    const auto connection = methodName();
    summary->setText(mode.isEmpty() ? connection : connection + " · " + mode);
    if (live && !waylandSession() && QGuiApplication::screens().size() == 1)
        statusText->setText("Mirroring the only X11 display. Desktop extension needs a second X11 output or GNOME Wayland.");
    else if (next.wifiReady && !next.wifiDiscovery && next.phase == Phase::waiting)
        statusText->setText(detail + " Network discovery is unavailable. Use the pairing QR or a saved PC address.");
    else
        statusText->setText(detail);
    if (live && next.temporary)
        statusText->setText("Temporary mode · Your saved profile is unchanged. " + statusText->text());
    else if (live && next.renderedFps > 0)
        statusText->setText("First frame displayed. " + statusText->text());
    footer->setText(pending ? "Display settings changed. Apply or discard your edits." :
                    live ? "Streaming via " + connection : state);
    const bool failed = next.phase == Phase::error;
    healthIcon->setText(failed ? "!" : "●");
    healthIcon->setStyleSheet(QString("color: %1;").arg(colors[live ? "Success" : failed ? "Error" : "Muted"]));
    health->setText(next.phase == Phase::paused ? "Paused" : state);
    healthDetail->setText(failed ? connection : connection + " · " + detail);
    healthError->setText(detail);
    errorDetails->setVisible(failed);
    sessionState->setText(live ? "Streaming via " + connection : "No active stream");
    for (auto* item : methods) item->setEnabled(!live && !next.resettingWifi);
    for (auto* item : diagnosticMethods) item->setEnabled(!live && !next.resettingWifi);
    const bool pairingAvailable = next.wifiReady && next.phase == Phase::waiting;
    pair->setVisible(pairingAvailable);
    if (pairingDialog && !pairingAvailable) pairingDialog->reject();
    wifiSettings->setVisible(method == Transport::wifi);
    resetPairing->setEnabled(!next.resettingWifi);
    start->setVisible(next.phase == Phase::paused || next.phase == Phase::error);
    pause->setVisible(next.phase != Phase::paused);
    start->setEnabled(!next.resettingWifi);
    pause->setEnabled(!next.resettingWifi);
    pause->setText(live ? "Disconnect" : connecting ? "Cancel connection" : "Pause auto-connect");
    retryNative->setVisible(failed && (applied["divisor"].toInt() != 1 || applied["fps"].toInt() != 60 ||
                                            applied["encoder"].toString() != "auto"));
    const bool custom = quality->currentIndex() == 5;
    const bool legacy = quality->currentIndex() == qualityNames.size();
    manualRow->setVisible(custom);
    limit->setEnabled(!custom);
    bandwidth->setVisible(!custom && limit->isChecked());
    presetHint->setText((preset->currentIndex() == 0 ? QString("Manual settings") : preset->currentText()) +
                        " · " + resolution->currentText() + " · " + frameRate->currentText());
    edits->setVisible(pending);
    QString hint = custom ? QString("Fixed target of %1 Mbps.").arg(manual->value()) :
        legacy ? "Your previous image quality is preserved until the first connection." :
        "Target depends on resolution and frame rate.";
    if (next.targetMbps && !pending) {
        hint = QString("%1 Mbps target").arg(next.targetMbps);
        if (next.adaptive) hint += " · Adaptive " + connection;
        hint += ".";
    }
    if (!custom && limit->isChecked()) hint += QString(" Limited to %1 Mbps.").arg(bandwidth->value());
    qualityHint->setText(hint);
    auto encoding = live ? QString("Active encoder · %1").arg(q(encoderLabel(next.encoder))) : QString("No active encoder");
    if (live && !next.encoderFallback.empty()) encoding += "\n" + q(next.encoderFallback);
    encoder->setText(encoding);
    const bool supportsTouch = waylandSession();
    place->setEnabled(live && !next.connector.empty());
    placement->setEnabled(place->isEnabled());
    if (!place->isEnabled())
        placementStatus->setText(supportsTouch ? "Start a GNOME virtual display to change its position." :
                                                "Use Arrange displays to position your X11 outputs.");
    else if (current.session != next.session)
        placementStatus->setText("Preview for 15 seconds before keeping this position for the current session.");
    touchQuick->setChecked(live && next.liveTouch ? (next.touchState & 1u) : touchSettings->isChecked());
    if (live && next.liveTouch && (next.session != current.session || next.touchState != current.touchState))
        touchMethod->setCurrentIndex(next.touchState & 2u ? 0 : 1);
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
    auto statistics = live ? QString("%1 · %2 FPS · HEVC").arg(mode).arg(next.mode.fps) : "No active stream";
    if (live && !next.usbSpeed.empty()) statistics += "\nUSB link · " + q(next.usbSpeed);
    if (live && next.receiverBuild) statistics += QString("\nAndroid build · %1").arg(next.receiverBuild);
    if (live && next.sample) {
        statistics += QString("\nEncode latency · %1 ms\nCapture and conversion · %2 ms\nSend time · %3 ms"
                              "\nRepeated frames · %4 FPS\nMissed host slots · %5")
            .arg(next.encodeMs, 0, 'f', 2).arg(next.captureMs, 0, 'f', 2).arg(next.sendMs, 0, 'f', 2)
            .arg(std::max(0.0, next.sentFps - next.captureFps), 0, 'f', 1).arg(next.dropped);
    }
    if (live && next.pipeline && next.renderedFps >= 0) {
        const auto& f = next.feedback;
        statistics += QString("\nDecoder wait · %1 ms\nFirst render · %2 ms\nFrame intervals p95 / p99 · %3 / %4 ms"
                              "\nAndroid drops · %5\nMissed intervals · %6\nDecoder queue · %7 frames"
                              "\nDecode to render · %8 ms\nLatency mode · %9")
            .arg(next.decoderWaitMs).arg(f.firstRenderUs / 1000.0, 0, 'f', 1)
            .arg(f.p95Us / 1000.0, 0, 'f', 1).arg(f.p99Us / 1000.0, 0, 'f', 1)
            .arg(f.drops).arg(f.missed).arg(f.queueFrames).arg(f.decodeToRenderUs / 1000.0, 0, 'f', 1)
            .arg(timingNames.at(f.preset));
    }
    delivery->setText(live ? streamHealth(next) : "Connect Android to measure delivery.");
    activeTarget->setText(statistics);
    fresh->setText(live && next.sample ? QString::number(next.captureFps, 'f', 0) : "—");
    sent->setText(live && next.sample ? QString::number(next.sentFps, 'f', 0) : "—");
    rendered->setText(live && next.renderedFps >= 0 ? QString::number(next.renderedFps, 'f', 0) : "—");
    latency->setText(live && next.renderUs ? QString::number(next.renderUs / 1000.0, 'f', 1) : "—");
    mbps->setText(live && next.sample ? QString::number(next.mbps, 'f', 1) : "—");
    if (!live || next.session != current.session || next.sample < lastSample)
        for (auto* graph : graphs) graph->clear();
    if (live && next.sample && next.sample != lastSample) {
        graphs[0]->sample(next.sentFps, next.mode.fps);
        if (next.renderUs) graphs[1]->sample(next.renderUs / 1000.0);
        else graphs[1]->clear();
        graphs[2]->sample(next.mbps, next.targetMbps);
        qInfo().noquote() << q(encoderLabel(next.encoder)) << mode << "target" << next.mode.fps
                          << "FPS, sent" << sent->text() << "FPS, fresh" << fresh->text()
                          << "FPS, rendered" << rendered->text() << "FPS, encode" << next.encodeMs
                          << "ms, render round trip" << latency->text() << "ms, video" << mbps->text()
                          << "Mbps, target" << next.targetMbps << "Mbps";
    }
    lastSample = next.sample;
    current = next;
    if (trial) measure(next);
    const bool testing = trial.has_value();
    installApk->setEnabled(next.phase == Phase::paused && !next.resettingWifi && !testing);
    displayCard->setEnabled(!testing);
    touchSettings->setEnabled(!testing && supportsTouch);
    touchMethod->setEnabled(!testing && supportsTouch);
    outputs->setEnabled(!testing && outputs->count() > 0);
    devices->setEnabled(!testing);
    if (testing) {
        for (auto* item : methods) item->setEnabled(false);
        for (auto* item : diagnosticMethods) item->setEnabled(false);
        start->hide();
        pair->hide();
        pause->hide();
        retryNative->hide();
        resetPairing->setEnabled(false);
    }
    const bool ready = live && next.renderedFps > 0 && next.pipeline && next.temporarySupported &&
                       !pending && !next.temporary;
    benchmarkButton->setEnabled(testing || ready);
    benchmarkButton->setText(testing ? "Cancel benchmark" : "Run benchmark");
    recommend->setVisible(!testing && recommendation && ready && testedDevice == next.device);
    if (!testing) {
        const bool showReport = !benchmarkReport.isEmpty() && (!live || next.device == testedDevice);
        benchmarkStatus->setText(showReport ? benchmarkReport : ready ? "Ready to test." :
            "Connect a compatible Android receiver and apply any pending changes first.");
    }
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
                                  "Start a stream to check virtual monitor creation. The monitor requires GNOME Wayland and PipeWire.",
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

    CheckResult transport;
    transport.title = methodName();
    QString receiver;
    if (method == Transport::usb) {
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
        transport.status = accessible ? "Ready" : list.empty() ? "Device missing" : permissionNeeded ? "Permission needed" : "Unavailable";
        if (list.empty()) usbDetails << "Connect a supported Android device using a USB data cable.";
        if (permissionNeeded) usbDetails << "Install the USB access rule from the Linux setup guide and reconnect the cable.";
        transport.detail = usbDetails.join('\n');
        transport.tone = accessible ? "pass" : "warn";
        receiver = "Open addiDisplay on Android, select USB Accessory and allow access when prompted.";
    } else if (method == Transport::adb) {
        const auto list = host.adbStatus();
        const bool authorized = std::ranges::any_of(list.devices, &AdbDevice::authorized);
        QStringList devices;
        for (const auto& item : list.devices)
            devices << QString("%1 · %2 (%3)").arg(q(item.name), q(item.serial), q(item.state));
        transport.status = live ? "Forwarding active" : !list.error.empty() ? "Unavailable" : authorized ? "Authorized device" : "Waiting for authorization";
        transport.detail = list.error.empty() ? devices.join('\n') : q(list.error);
        if (transport.detail.isEmpty()) transport.detail = "Connect Android with a USB data cable and allow USB debugging.";
        transport.tone = live || authorized ? "pass" : "warn";
        receiver = "Install addiDisplay on Android and unlock the selected device. The host opens the app when ADB is ready.";
    } else {
        transport.status = state.wifiReady ? (state.wifiDiscovery ? "Listening" : "Discovery unavailable") :
            state.phase == Phase::error ? "Unavailable" : "Inactive";
        transport.detail = state.wifiReady ? QString("Encrypted Wi-Fi uses TCP %1 and local discovery uses UDP %2.\n%3")
            .arg(wifiPort).arg(wifiDiscoveryPort).arg(usbId->text()) : q(state.detail);
        transport.tone = state.wifiReady && state.wifiDiscovery ? "pass" : "warn";
        receiver = "Select Wi-Fi on Android, then scan the host’s pairing QR, paste its pairing code or reconnect to a saved PC.";
    }
    results.push_back(transport);
    results.push_back({"Android receiver", live ? "Connected" : state.phase == Phase::pairing ? "Connecting" : "Inactive",
                       live ? "The Android receiver negotiated a streaming session." : receiver,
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
        const QString symbol = (tone == "warn" || tone == "error") ? "!" : "●";
        auto* status = label(symbol + "  " + result.status, "checkStatus", true);
        status->setProperty("tone", result.tone);
        status->setAccessibleName(result.status);
        expand(resultLayout, result.title, status)->addWidget(label(result.detail, "description", true));
        checkResults->addWidget(resultRow);
        report << result.title + " — " + result.status + "\n" + result.detail;
    }
    report.prepend("addiDisplay for Linux " + QApplication::applicationVersion() + " · " + methodName());
    if (live)
        report << activeTarget->text() + "\nRendered FPS · " + rendered->text() +
                  "\nRender round trip (ms) · " + latency->text() + "\n" + delivery->text();
    if (!benchmarkReport.isEmpty() && state.device == testedDevice) report << benchmarkReport;
    lastReport = report.join("\n\n");
    checks->setText("Checks complete. Expand a result for details and next steps.");
    checkTime->setText("Last checked " + QLocale().toString(QDateTime::currentDateTime(), QLocale::ShortFormat));
    checkTime->show();
    healthComponents->setText(QString("%1 · %2 | Virtual display · %3").arg(transport.title, transport.status, results.front().status));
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

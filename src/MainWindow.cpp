#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

#include "MainWindow.h"
#include "PaintCanvas.h"

#include <QApplication>
#include <QCheckBox>
#include <QGuiApplication>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QPointF>
#include <QScreen>
#include <QClipboard>
#include <QCloseEvent>
#include <QComboBox>
#include <QDateTime>
#include <QDir>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QFrame>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QImageReader>
#include <QInputDialog>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QMimeData>
#include <QProgressBar>
#include <QPushButton>
#include <QRandomGenerator>
#include <QRegularExpression>
#include <QScrollArea>
#include <QSaveFile>
#include <QSlider>
#include <QSpinBox>
#include <QPair>
#include <QPixmap>
#include <QStandardPaths>
#include <QStatusBar>
#include <QUrl>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>
#include <functional>
#include <limits>
#include <utility>

namespace {

#ifdef Q_OS_WIN
QPoint toPhysicalScreenPoint(const QPoint& logical) {
    if (QScreen* screen = QGuiApplication::screenAt(logical)) {
        const QRect g = screen->geometry();
        const qreal dpr = screen->devicePixelRatio();
        return QPoint(qRound(g.x() * dpr + (logical.x() - g.x()) * dpr),
                      qRound(g.y() * dpr + (logical.y() - g.y()) * dpr));
    }
    return logical;
}

bool sendMouseInput(const QPoint& logical, DWORD flags) {
    const QPoint physical = toPhysicalScreenPoint(logical);
    const int left = GetSystemMetrics(SM_XVIRTUALSCREEN);
    const int top = GetSystemMetrics(SM_YVIRTUALSCREEN);
    const int width = std::max(1, GetSystemMetrics(SM_CXVIRTUALSCREEN));
    const int height = std::max(1, GetSystemMetrics(SM_CYVIRTUALSCREEN));
    INPUT input{};
    input.type = INPUT_MOUSE;
    input.mi.dx = LONG((qint64(physical.x() - left) * 65535) / std::max(1, width - 1));
    input.mi.dy = LONG((qint64(physical.y() - top) * 65535) / std::max(1, height - 1));
    input.mi.dwFlags = flags | MOUSEEVENTF_ABSOLUTE | MOUSEEVENTF_VIRTUALDESK;
    return SendInput(1, &input, sizeof(INPUT)) == 1;
}

bool clickScreenPoint(const QPoint& point) {
    if (!sendMouseInput(point, MOUSEEVENTF_MOVE)) return false;
    INPUT events[2]{};
    events[0].type = INPUT_MOUSE;
    events[0].mi.dwFlags = MOUSEEVENTF_LEFTDOWN;
    events[1].type = INPUT_MOUSE;
    events[1].mi.dwFlags = MOUSEEVENTF_LEFTUP;
    return SendInput(2, events, sizeof(INPUT)) == 2;
}

bool typeHexAt(const QPoint& point, const QString& hex) {
    if (hex.size() != 6 || !clickScreenPoint(point)) return false;
    INPUT events[18]{};
    int n = 0;
    auto key = [&events, &n](WORD vk, DWORD flags) {
        events[n].type = INPUT_KEYBOARD;
        events[n].ki.wVk = vk;
        events[n].ki.dwFlags = flags;
        ++n;
    };
    key(VK_CONTROL, 0);
    key('A', 0);
    key('A', KEYEVENTF_KEYUP);
    key(VK_CONTROL, KEYEVENTF_KEYUP);
    for (QChar ch : hex) {
        events[n].type = INPUT_KEYBOARD;
        events[n].ki.wScan = ch.unicode();
        events[n].ki.dwFlags = KEYEVENTF_UNICODE;
        ++n;
        events[n].type = INPUT_KEYBOARD;
        events[n].ki.wScan = ch.unicode();
        events[n].ki.dwFlags = KEYEVENTF_UNICODE | KEYEVENTF_KEYUP;
        ++n;
    }
    key(VK_RETURN, 0);
    key(VK_RETURN, KEYEVENTF_KEYUP);
    return SendInput(UINT(n), events, sizeof(INPUT)) == UINT(n);
}

bool drawMouseStroke(const QPoint& start, const QPoint& end) {
    const QPoint middle((start.x() + end.x()) / 2, (start.y() + end.y()) / 2);
    if (!sendMouseInput(start, MOUSEEVENTF_MOVE)) return false;
    INPUT events[4]{};
    events[0].type = INPUT_MOUSE;
    events[0].mi.dwFlags = MOUSEEVENTF_LEFTDOWN;
    const QPoint path[] = {middle, end};
    for (int i = 0; i < 2; ++i) {
        const QPoint physical = toPhysicalScreenPoint(path[i]);
        const int left = GetSystemMetrics(SM_XVIRTUALSCREEN);
        const int top = GetSystemMetrics(SM_YVIRTUALSCREEN);
        const int width = std::max(1, GetSystemMetrics(SM_CXVIRTUALSCREEN));
        const int height = std::max(1, GetSystemMetrics(SM_CYVIRTUALSCREEN));
        events[i + 1].type = INPUT_MOUSE;
        events[i + 1].mi.dx = LONG((qint64(physical.x() - left) * 65535) / std::max(1, width - 1));
        events[i + 1].mi.dy = LONG((qint64(physical.y() - top) * 65535) / std::max(1, height - 1));
        events[i + 1].mi.dwFlags = MOUSEEVENTF_MOVE | MOUSEEVENTF_ABSOLUTE | MOUSEEVENTF_VIRTUALDESK;
    }
    events[3].type = INPUT_MOUSE;
    events[3].mi.dwFlags = MOUSEEVENTF_LEFTUP;
    return SendInput(4, events, sizeof(INPUT)) == 4;
}

void releaseLeftButton() {
    INPUT input{};
    input.type = INPUT_MOUSE;
    input.mi.dwFlags = MOUSEEVENTF_LEFTUP;
    SendInput(1, &input, sizeof(INPUT));
}

bool isRustForegroundWindow() {
    const HWND window = GetForegroundWindow();
    if (!window) return false;
    DWORD processId = 0;
    GetWindowThreadProcessId(window, &processId);
    HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, processId);
    if (!process) return false;
    wchar_t path[32768]{};
    DWORD length = 32768;
    const BOOL ok = QueryFullProcessImageNameW(process, 0, path, &length);
    CloseHandle(process);
    if (!ok) return false;
    const QString executable = QFileInfo(QString::fromWCharArray(path, int(length))).fileName();
    return executable.compare(QStringLiteral("RustClient.exe"), Qt::CaseInsensitive) == 0 ||
           executable.compare(QStringLiteral("Rust.exe"), Qt::CaseInsensitive) == 0;
}
#endif

class RustCalibrationOverlay final : public QWidget {
public:
    RustCalibrationOverlay(const QRect& desktop,
                           std::function<void(const QRect&, const QPoint&)> selected,
                           QWidget* owner)
        : QWidget(owner, Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint | Qt::Tool),
          selected_(std::move(selected)) {
        setGeometry(desktop);
        setAttribute(Qt::WA_TranslucentBackground);
        setMouseTracking(true);
        setFocusPolicy(Qt::StrongFocus);
        setCursor(Qt::CrossCursor);
        setWindowTitle(QStringLiteral("Калибровка Rust"));
        show();
        raise();
        activateWindow();
        setFocus();
    }

protected:
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.fillRect(rect(), QColor(0, 0, 0, 96));
        p.setPen(Qt::white);
        p.setBrush(QColor(25, 28, 36, 230));
        const QRect banner(24, 24, std::max(1, std::min(700, width() - 48)), 58);
        p.drawRoundedRect(banner, 8, 8);
        QString instruction;
        if (step_ == 0) instruction = QStringLiteral("Клик 1/3: верхний левый угол холста Rust");
        else if (step_ == 1) instruction = QStringLiteral("Клик 2/3: нижний правый угол холста Rust");
        else instruction = QStringLiteral("Клик 3/3: по центру HEX-поля ввода цвета (без #)");
        p.drawText(banner.adjusted(12, 0, -8, 0), Qt::AlignVCenter | Qt::AlignLeft,
                   instruction + QStringLiteral("   ·   Esc — отмена"));

        if (step_ >= 2) {
            const QRect area(mapFromGlobal(topLeft_), mapFromGlobal(bottomRight_));
            p.setPen(QPen(QColor(255, 210, 80), 2, Qt::DashLine));
            p.setBrush(QColor(255, 210, 80, 30));
            p.drawRect(area);
            p.setPen(Qt::white);
            p.drawText(area.topLeft() + QPoint(4, -6), QStringLiteral("Холст Rust"));
        }
        for (int i = 0; i < step_; ++i) {
            const QPoint point = mapFromGlobal(i == 0 ? topLeft_ : bottomRight_);
            p.setPen(QPen(QColor(255, 210, 80), 2));
            p.drawLine(point + QPoint(-8, 0), point + QPoint(8, 0));
            p.drawLine(point + QPoint(0, -8), point + QPoint(0, 8));
        }
        if (step_ == 3) {
            const QPoint point = mapFromGlobal(hexPoint_);
            p.setPen(QPen(QColor(100, 220, 255), 2));
            p.drawEllipse(point, 8, 8);
            p.drawText(point + QPoint(12, -8), QStringLiteral("HEX"));
        }
    }

    void mouseMoveEvent(QMouseEvent*) override {}

    void mousePressEvent(QMouseEvent* e) override {
        if (e->button() != Qt::LeftButton) return;
        const QPoint global = mapToGlobal(e->pos());
        if (step_ == 0) {
            topLeft_ = global;
            step_ = 1;
        } else if (step_ == 1) {
            if (global.x() <= topLeft_.x() || global.y() <= topLeft_.y()) return;
            bottomRight_ = global;
            step_ = 2;
        } else {
            hexPoint_ = global;
            step_ = 3;
            if (selected_) selected_(QRect(topLeft_, bottomRight_), hexPoint_);
            close();
            deleteLater();
            return;
        }
        update();
    }

    void keyPressEvent(QKeyEvent* e) override {
        if (e->key() == Qt::Key_Escape) {
            close();
            deleteLater();
            return;
        }
        QWidget::keyPressEvent(e);
    }

private:
    std::function<void(const QRect&, const QPoint&)> selected_;
    QPoint topLeft_;
    QPoint bottomRight_;
    QPoint hexPoint_;
    int step_ = 0;
};

QWidget* sliderRow(QSlider* s, QLabel* l) {
    auto* w = new QWidget;
    auto* h = new QHBoxLayout(w);
    h->setContentsMargins(0, 0, 0, 0);
    h->setSpacing(6);
    h->addWidget(s, 1);
    h->addWidget(l);
    return w;
}

// Ровно 6 hex-символов, без #
QString hexFromEdit(const QLineEdit* ed) {
    QString t = ed->text();
    t.remove(QRegularExpression(QStringLiteral("[^0-9A-Fa-f]")));
    t = t.left(6).toUpper();
    while (t.size() < 6) t.append(QLatin1Char('0'));
    return t;
}

QJsonObject settingsToJson(const Settings& s) {
    QJsonObject o;
    o[QStringLiteral("w")] = s.width;
    o[QStringLiteral("h")] = s.height;
    o[QStringLiteral("palette")] = s.paletteSize;
    o[QStringLiteral("quality")] = s.quality;
    o[QStringLiteral("coverage")] = s.coverage;
    o[QStringLiteral("strokeSize")] = s.strokeSize;
    o[QStringLiteral("crop")] = s.cropMode;
    o[QStringLiteral("bgFromImage")] = s.bgFromImage;
    o[QStringLiteral("bg")] = s.bgHex;
    o[QStringLiteral("seed")] = int(s.seed);
    o[QStringLiteral("speed")] = s.speed;
    return o;
}

Settings settingsFromJson(const QJsonObject& o) {
    Settings s;
    s.width = qBound(200, o.value(QStringLiteral("w")).toInt(s.width), 4096);
    s.height = qBound(200, o.value(QStringLiteral("h")).toInt(s.height), 4096);
    s.paletteSize = qBound(4, o.value(QStringLiteral("palette")).toInt(s.paletteSize), 24);
    s.quality = qBound(0, o.value(QStringLiteral("quality")).toInt(s.quality), 2);
    s.coverage = qBound(30, o.value(QStringLiteral("coverage")).toInt(s.coverage), 200);
    s.strokeSize = qBound(40, o.value(QStringLiteral("strokeSize")).toInt(s.strokeSize), 200);
    s.cropMode = qBound(0, o.value(QStringLiteral("crop")).toInt(s.cropMode), 2);
    s.bgFromImage = o.value(QStringLiteral("bgFromImage")).toBool(s.bgFromImage);
    s.bgHex = o.value(QStringLiteral("bg")).toString(s.bgHex);
    s.bgHex.remove(QRegularExpression(QStringLiteral("[^0-9A-Fa-f]")));
    s.bgHex = s.bgHex.left(6).toUpper();
    while (s.bgHex.size() < 6) s.bgHex.append(QLatin1Char('0'));
    s.seed = quint32(qBound(0, o.value(QStringLiteral("seed")).toInt(int(s.seed)), 999999));
    s.speed = qBound(100, o.value(QStringLiteral("speed")).toInt(s.speed), 4000);
    return s;
}

} // namespace

MainWindow::MainWindow(QWidget* parent) : QMainWindow(parent) {
    setWindowTitle(QStringLiteral("Painter %1 — живопись по картинке")
                       .arg(QStringLiteral(PAINTER_VERSION)));
    resize(1360, 880);
    setAcceptDrops(true);

    thinker_ = new Thinker(this);
    connect(thinker_, &Thinker::progress, this, &MainWindow::onThinkerProgress);
    connect(thinker_, &QThread::finished, this, &MainWindow::onThinkerFinished);
    rustTimer_ = new QTimer(this);
    rustTimer_->setInterval(16);
    connect(rustTimer_, &QTimer::timeout, this, &MainWindow::rustDrawingTick);

    auto* central = new QWidget(this);
    auto* root = new QHBoxLayout(central);
    root->setContentsMargins(10, 10, 10, 10);
    root->setSpacing(10);

    auto* panel = new QWidget;
    auto* pv = new QVBoxLayout(panel);
    pv->setContentsMargins(6, 6, 6, 6);
    pv->setSpacing(8);

    // --- картинка ---
    auto* openBtn = new QPushButton(QStringLiteral("🖼 Открыть картинку..."));
    connect(openBtn, &QPushButton::clicked, this, &MainWindow::openImage);
    pv->addWidget(openBtn);

    auto* dropHint = new QLabel(QStringLiteral("или перетащите файл в окно"));
    dropHint->setObjectName(QStringLiteral("hint"));
    dropHint->setAlignment(Qt::AlignCenter);
    pv->addWidget(dropHint);

    preview_ = new QLabel(QStringLiteral("превью нет"));
    preview_->setObjectName(QStringLiteral("preview"));
    preview_->setFixedSize(310, 150);
    preview_->setAlignment(Qt::AlignCenter);
    pv->addWidget(preview_, 0, Qt::AlignHCenter);

    // --- область экрана Rust ---
    auto* rustArea = new QGroupBox(QStringLiteral("Rust — область рисования"));
    auto* rustLayout = new QVBoxLayout(rustArea);
    auto* selectAreaBtn = new QPushButton(QStringLiteral("Указать холст и HEX-поле…"));
    screenRegionLbl_ = new QLabel(QStringLiteral("Калибровка не выполнена"));
    screenRegionLbl_->setObjectName(QStringLiteral("hint"));
    screenRegionLbl_->setWordWrap(true);
    rustFillBoard_ = new QCheckBox(QStringLiteral("Заполнять всю табличку (растянуть фото)"));
    rustFillBoard_->setChecked(true);
    rustFillBoard_->setToolTip(QStringLiteral(
        "Включено: фото заполняет всю область, но соотношение сторон может измениться. "
        "Выключите, чтобы сохранить пропорции и оставить поля при несовпадении форматов."));
    rustPixelBrush_ = new QCheckBox(QStringLiteral("Пиксельный режим для квадратной кисти 1 px"));
    rustPixelBrush_->setChecked(true);
    rustPixelBrush_->setToolTip(QStringLiteral(
        "Квантует изображение в цветовую мозаику и объединяет соседние пиксели одного цвета "
        "в горизонтальные проходы. Для кисти Rust размером 1 px."));
    exportRustPlanBtn_ = new QPushButton(QStringLiteral("Экспорт плана Rust (JSON)"));
    exportRustPlanBtn_->setEnabled(false);
    rustRunBtn_ = new QPushButton(QStringLiteral("Рисовать в Rust"));
    rustRunBtn_->setToolTip(QStringLiteral("Скорость Rust: до 60 сегментов/с. F10 — аварийный стоп."));
    rustRunBtn_->setEnabled(false);
    connect(selectAreaBtn, &QPushButton::clicked, this, &MainWindow::calibrateRust);
    connect(exportRustPlanBtn_, &QPushButton::clicked, this, &MainWindow::exportRustPlan);
    connect(rustRunBtn_, &QPushButton::clicked, this, &MainWindow::startRustDrawing);
    rustLayout->addWidget(selectAreaBtn);
    rustLayout->addWidget(screenRegionLbl_);
    rustLayout->addWidget(rustFillBoard_);
    rustLayout->addWidget(rustPixelBrush_);
    rustLayout->addWidget(rustRunBtn_);
    rustLayout->addWidget(exportRustPlanBtn_);
    pv->addWidget(rustArea);

    // --- 2 стороны ---
    auto* g1 = new QGroupBox(QStringLiteral("Картина — 2 стороны"));
    auto* f1 = new QFormLayout(g1);
    widthSpin_ = new QSpinBox;
    widthSpin_->setRange(200, 4096);
    widthSpin_->setValue(1280);
    heightSpin_ = new QSpinBox;
    heightSpin_->setRange(200, 4096);
    heightSpin_->setValue(720);
    crop_ = new QComboBox;
    crop_->addItems({QStringLiteral("Обрезать (заполнить)"),
                     QStringLiteral("Вписать (с полями)"),
                     QStringLiteral("Растянуть")});
    f1->addRow(QStringLiteral("Ширина, px"), widthSpin_);
    f1->addRow(QStringLiteral("Высота, px"), heightSpin_);
    f1->addRow(QStringLiteral("Вписание"), crop_);
    pv->addWidget(g1);

    // --- обработка ---
    auto* g2 = new QGroupBox(QStringLiteral("Обработка"));
    auto* f2 = new QFormLayout(g2);
    palSpin_ = new QSpinBox;
    palSpin_->setRange(4, 24);
    palSpin_->setValue(12);
    qual_ = new QComboBox;
    qual_->addItems({QStringLiteral("Быстро"), QStringLiteral("Обычно"), QStringLiteral("Детально")});
    qual_->setCurrentIndex(1);

    covSlider_ = new QSlider(Qt::Horizontal);
    covSlider_->setRange(30, 200);
    covSlider_->setValue(100);
    covLbl_ = new QLabel(QStringLiteral("100%"));
    covLbl_->setMinimumWidth(46);
    covLbl_->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    connect(covSlider_, &QSlider::valueChanged, this,
            [this](int v) { covLbl_->setText(QStringLiteral("%1%").arg(v)); });

    szSlider_ = new QSlider(Qt::Horizontal);
    szSlider_->setRange(40, 200);
    szSlider_->setValue(100);
    szLbl_ = new QLabel(QStringLiteral("100%"));
    szLbl_->setMinimumWidth(46);
    szLbl_->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    connect(szSlider_, &QSlider::valueChanged, this,
            [this](int v) { szLbl_->setText(QStringLiteral("%1%").arg(v)); });

    f2->addRow(QStringLiteral("Цветов (палитра)"), palSpin_);
    f2->addRow(QStringLiteral("Качество"), qual_);
    f2->addRow(QStringLiteral("Покрытие"), sliderRow(covSlider_, covLbl_));
    f2->addRow(QStringLiteral("Размер мазка"), sliderRow(szSlider_, szLbl_));
    pv->addWidget(g2);

    // --- фон ---
    auto* g3 = new QGroupBox(QStringLiteral("Фон"));
    auto* h3 = new QHBoxLayout(g3);
    chkBg_ = new QCheckBox(QStringLiteral("Из картинки"));
    chkBg_->setChecked(true);
    bgEdit_ = new QLineEdit(QStringLiteral("12121A"));
    bgEdit_->setInputMask(QStringLiteral(">HHHHHH"));
    bgEdit_->setMaximumWidth(92);
    bgEdit_->setEnabled(false);
    bgEdit_->setToolTip(QStringLiteral("HEX-код фона без # (RRGGBB)"));
    connect(chkBg_, &QCheckBox::toggled, this, [this](bool on) { bgEdit_->setEnabled(!on); });
    h3->addWidget(chkBg_);
    h3->addStretch(1);
    h3->addWidget(new QLabel(QStringLiteral("HEX")));
    h3->addWidget(bgEdit_);
    pv->addWidget(g3);

    // --- сид ---
    auto* g4 = new QGroupBox(QStringLiteral("Сид (повторяемость)"));
    auto* h4 = new QHBoxLayout(g4);
    seedSpin_ = new QSpinBox;
    seedSpin_->setRange(0, 999999);
    seedSpin_->setValue(42);
    auto* diceBtn = new QPushButton(QStringLiteral("🎲 Случайный"));
    connect(diceBtn, &QPushButton::clicked, this, &MainWindow::randomizeSeed);
    h4->addWidget(seedSpin_, 1);
    h4->addWidget(diceBtn);
    pv->addWidget(g4);

    // --- управление ---
    startBtn_ = new QPushButton(QStringLiteral("▶ Старт"));
    startBtn_->setObjectName(QStringLiteral("primary"));
    pauseBtn_ = new QPushButton(QStringLiteral("⏸ Пауза"));
    pauseBtn_->setEnabled(false);
    stopBtn_ = new QPushButton(QStringLiteral("⏹ Стоп"));
    stopBtn_->setEnabled(false);
    connect(startBtn_, &QPushButton::clicked, this, &MainWindow::startRender);
    connect(pauseBtn_, &QPushButton::clicked, this, &MainWindow::togglePause);
    connect(stopBtn_, &QPushButton::clicked, this, &MainWindow::stopRender);
    auto* btnRow = new QHBoxLayout;
    btnRow->addWidget(startBtn_);
    btnRow->addWidget(pauseBtn_);
    btnRow->addWidget(stopBtn_);
    pv->addLayout(btnRow);

    progress_ = new QProgressBar;
    progress_->setRange(0, 100);
    progress_->setValue(0);
    progress_->setFormat(QStringLiteral("%p%"));
    pv->addWidget(progress_);

    phaseLbl_ = new QLabel(QStringLiteral("Ожидание"));
    phaseLbl_->setObjectName(QStringLiteral("hint"));
    phaseLbl_->setAlignment(Qt::AlignCenter);
    pv->addWidget(phaseLbl_);

    // --- скорость ---
    auto* g5 = new QGroupBox(QStringLiteral("Скорость рисования"));
    auto* h5 = new QHBoxLayout(g5);
    speedSlider_ = new QSlider(Qt::Horizontal);
    speedSlider_->setRange(100, 4000);
    speedSlider_->setValue(900);
    speedLbl_ = new QLabel(QStringLiteral("900/с"));
    speedLbl_->setMinimumWidth(58);
    speedLbl_->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    connect(speedSlider_, &QSlider::valueChanged, this,
            [this](int v) {
                speedLbl_->setText(QStringLiteral("%1/с").arg(v));
                canvas_->setRate(v);
            });
    h5->addWidget(speedSlider_, 1);
    h5->addWidget(speedLbl_);
    pv->addWidget(g5);

    // --- экспорт / копирование ---
    exportBtn_ = new QPushButton(QStringLiteral("💾 Экспорт PNG"));
    exportBtn_->setEnabled(false);
    auto* copyAllBtn = new QPushButton(QStringLiteral("📋 Все HEX"));
    connect(exportBtn_, &QPushButton::clicked, this, &MainWindow::exportPng);
    connect(copyAllBtn, &QPushButton::clicked, this, &MainWindow::copyAllHex);
    auto* exRow = new QHBoxLayout;
    exRow->addWidget(exportBtn_);
    exRow->addWidget(copyAllBtn);
    pv->addLayout(exRow);

    // --- пресеты ---
    auto* g6 = new QGroupBox(QStringLiteral("Пресеты (сохранённые)"));
    auto* h6 = new QHBoxLayout(g6);
    presetCombo_ = new QComboBox;
    auto* saveBtn = new QPushButton(QStringLiteral("💾"));
    saveBtn->setToolTip(QStringLiteral("Сохранить текущие настройки"));
    auto* delBtn = new QPushButton(QStringLiteral("🗑"));
    delBtn->setToolTip(QStringLiteral("Удалить пресет"));
    h6->addWidget(presetCombo_, 1);
    h6->addWidget(saveBtn);
    h6->addWidget(delBtn);
    connect(presetCombo_, &QComboBox::currentTextChanged, this, &MainWindow::loadPreset);
    connect(saveBtn, &QPushButton::clicked, this, &MainWindow::savePreset);
    connect(delBtn, &QPushButton::clicked, this, &MainWindow::deletePreset);
    pv->addWidget(g6);

    // --- палитра ---
    auto* g7 = new QGroupBox(QStringLiteral("Палитра (HEX без #)"));
    paletteLayout_ = new QVBoxLayout(g7);
    paletteLayout_->setContentsMargins(8, 12, 8, 8);
    paletteLayout_->setSpacing(5);
    pv->addWidget(g7);
    pv->addStretch(1);
    buildPaletteRows({});

    // --- холст ---
    canvas_ = new PaintCanvas;
    connect(canvas_, &PaintCanvas::paintProgress, this, &MainWindow::onPaintProgress);
    connect(canvas_, &PaintCanvas::paintingFinished, this, &MainWindow::onPaintingFinished);

    auto* scroll = new QScrollArea;
    scroll->setWidget(panel);
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setFixedWidth(348);

    root->addWidget(scroll);
    root->addWidget(canvas_, 1);
    setCentralWidget(central);

    statusBar()->showMessage(QStringLiteral("Откройте картинку и нажмите «Старт»"), 5000);

    const bool fresh = seedDefaultPresets();
    refreshPresets(fresh ? QStringLiteral("Классика 16:9") : QString());
}

// ---------------------------------------------------------------- действия

void MainWindow::openImage() {
    const QString path = QFileDialog::getOpenFileName(
        this, QStringLiteral("Открыть картинку"), QDir::homePath(),
        QStringLiteral("Изображения (*.png *.jpg *.jpeg *.bmp *.webp *.gif);;Все файлы (*.*)"));
    if (!path.isEmpty()) loadImage(path);
}

void MainWindow::loadImage(const QString& path) {
    QImageReader reader(path);
    reader.setAutoTransform(true); // учитывать EXIF orientation у JPEG
    const QImage img = reader.read();
    if (img.isNull()) {
        QMessageBox::warning(this, QStringLiteral("Painter"),
                             QStringLiteral("Не удалось открыть:\n%1\n\n%2")
                                 .arg(path, reader.errorString()));
        return;
    }

    if (rustDrawingActive_ || rustWaitingForFocus_ || thinking_ ||
        (thinker_ && thinker_->isRunning()) ||
        (canvas_ && (canvas_->isPainting() || canvas_->isPaused()))) {
        stopRender();
    }
    source_ = img;
    if (canvas_) {
        canvas_->setPlan(PaintPlan{});
        setUiState(false, false);
        buildPaletteRows({});
        progress_->setRange(0, 100);
        progress_->setFormat(QStringLiteral("%p%"));
        progress_->setValue(0);
        phaseLbl_->setText(QStringLiteral("Ожидание"));
    }
    preview_->setPixmap(QPixmap::fromImage(source_)
                            .scaled(preview_->size() - QSize(8, 8),
                                    Qt::KeepAspectRatio, Qt::SmoothTransformation));
    statusBar()->showMessage(
        QStringLiteral("Загружено: %1 (%2×%3)")
            .arg(QFileInfo(path).fileName()).arg(img.width()).arg(img.height()), 5000);
}

Settings MainWindow::readSettings() const {
    Settings s;
    s.width = widthSpin_->value();
    s.height = heightSpin_->value();
    s.paletteSize = palSpin_->value();
    s.quality = qual_->currentIndex();
    s.coverage = covSlider_->value();
    s.strokeSize = szSlider_->value();
    s.cropMode = crop_->currentIndex();
    s.bgFromImage = chkBg_->isChecked();
    s.bgHex = hexFromEdit(bgEdit_);
    s.seed = quint32(seedSpin_->value());
    s.speed = speedSlider_->value();
    return s;
}

void MainWindow::applySettings(const Settings& s) {
    widthSpin_->setValue(s.width);
    heightSpin_->setValue(s.height);
    palSpin_->setValue(s.paletteSize);
    qual_->setCurrentIndex(s.quality);
    covSlider_->setValue(s.coverage);
    szSlider_->setValue(s.strokeSize);
    crop_->setCurrentIndex(s.cropMode);
    chkBg_->setChecked(s.bgFromImage);
    bgEdit_->setText(s.bgHex);
    seedSpin_->setValue(int(s.seed));
    speedSlider_->setValue(s.speed);
}

void MainWindow::startRender() {
    if (rustDrawingActive_ || rustWaitingForFocus_) return;
    if (source_.isNull()) {
        QMessageBox::information(this, QStringLiteral("Painter"),
                                 QStringLiteral("Сначала загрузите картинку "
                                                "(кнопка или перетащите файл в окно)."));
        return;
    }
    if (thinker_ && thinker_->isRunning()) return;

    canvas_->stopPainting();
    thinker_->configure(source_, readSettings());
    thinkTimer_.restart();

    progress_->setRange(0, 100);
    progress_->setFormat(QStringLiteral("%p%"));
    progress_->setValue(0);
    phaseLbl_->setText(QStringLiteral("Думает..."));
    setUiState(true, false);
    statusBar()->showMessage(QStringLiteral("Обдумываю картинку..."), 0);
    thinking_ = true;
    thinker_->start();
}

void MainWindow::togglePause() {
    if (canvas_->isPainting()) {
        canvas_->pausePainting();
        pauseBtn_->setText(QStringLiteral("▶ Продолжить"));
        phaseLbl_->setText(QStringLiteral("Пауза"));
    } else if (canvas_->isPaused()) {
        canvas_->resumePainting();
        pauseBtn_->setText(QStringLiteral("⏸ Пауза"));
        phaseLbl_->setText(QStringLiteral("Рисует..."));
    }
}

void MainWindow::stopRender() {
    if (rustDrawingActive_ || rustWaitingForFocus_) stopRustDrawing(false);
    if (thinking_) {
        ignoreNextThinkerFinished_ = true;
        if (thinker_ && thinker_->isRunning()) {
            thinker_->requestInterruption();
            thinker_->wait();
        }
        thinking_ = false;
    }
    canvas_->stopPainting();
    setUiState(false, false);
    progress_->setRange(0, 100);
    progress_->setFormat(QStringLiteral("%p%"));
    progress_->setValue(0);
    phaseLbl_->setText(QStringLiteral("Остановлено"));
    statusBar()->showMessage(QStringLiteral("Остановлено"), 3000);
}

void MainWindow::exportPng() {
    if (!canvas_->hasPlan()) return;
    QString dir = QStandardPaths::writableLocation(QStandardPaths::PicturesLocation);
    if (dir.isEmpty()) dir = QDir::homePath();
    const QString def = dir + QStringLiteral("/painting_") +
                        QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd_HHmmss")) +
                        QStringLiteral(".png");
    const QString path = QFileDialog::getSaveFileName(this, QStringLiteral("Сохранить картинку"),
                                                      def, QStringLiteral("PNG (*.png)"));
    if (path.isEmpty()) return;
    if (canvas_->exportPng(path)) {
        statusBar()->showMessage(QStringLiteral("Сохранено: %1").arg(path), 6000);
    } else {
        QMessageBox::warning(this, QStringLiteral("Painter"),
                             QStringLiteral("Не удалось сохранить:\n%1").arg(path));
    }
}

void MainWindow::copyAllHex() {
    QStringList all;
    for (QLineEdit* ed : paletteEdits_) {
        if (ed) all << ed->text();
    }
    if (all.isEmpty()) {
        statusBar()->showMessage(QStringLiteral("Палитра пока пуста"), 3000);
        return;
    }
    QApplication::clipboard()->setText(all.join(QLatin1Char(' ')));
    statusBar()->showMessage(QStringLiteral("Скопировано цветов: %1").arg(all.size()), 4000);
}

void MainWindow::randomizeSeed() {
    seedSpin_->setValue(int(QRandomGenerator::global()->bounded(1000000)));
}

void MainWindow::calibrateRust() {
    if (rustDrawingActive_ || rustWaitingForFocus_) return;
    QRect desktop;
    for (QScreen* screen : QGuiApplication::screens()) {
        desktop = desktop.isNull() ? screen->geometry() : desktop.united(screen->geometry());
    }
    if (desktop.isNull()) {
        QMessageBox::warning(this, QStringLiteral("Painter"),
                             QStringLiteral("Не удалось определить геометрию экранов."));
        return;
    }

    new RustCalibrationOverlay(desktop, [this](const QRect& area, const QPoint& hexPoint) {
        screenRegionX_ = area.x();
        screenRegionY_ = area.y();
        screenRegionW_ = area.width();
        screenRegionH_ = area.height();
        hexFieldX_ = hexPoint.x();
        hexFieldY_ = hexPoint.y();
        rustCalibrated_ = true;
        screenRegionLbl_->setText(
            QStringLiteral("Холст: (%1,%2) → (%3,%4), %5×%6 · HEX: (%7,%8)")
                .arg(screenRegionX_).arg(screenRegionY_)
                .arg(screenRegionX_ + screenRegionW_ - 1)
                .arg(screenRegionY_ + screenRegionH_ - 1)
                .arg(screenRegionW_).arg(screenRegionH_)
                .arg(hexFieldX_).arg(hexFieldY_));
        const bool calibrated = screenRegionW_ > 0 && screenRegionH_ > 0;
        const bool busy = thinking_ || (thinker_ && thinker_->isRunning()) ||
                          (canvas_ && (canvas_->isPainting() || canvas_->isPaused()));
        exportRustPlanBtn_->setEnabled(calibrated && canvas_ && canvas_->hasPlan());
        rustRunBtn_->setEnabled(calibrated && canvas_ && canvas_->hasPlan() && !busy);
        statusBar()->showMessage(QStringLiteral("Калибровка холста и HEX-поля завершена"), 4000);
    }, this);
}

QVector<Stroke> MainWindow::buildRustRasterStrokes() const {
    QVector<Stroke> strokes;
    if (!canvas_ || !canvas_->hasPlan() || screenRegionW_ <= 0 || screenRegionH_ <= 0)
        return strokes;

    const PaintPlan& plan = canvas_->plan();
    if (plan.base.isNull() || plan.palette.isEmpty()) return strokes;

    const bool fillBoard = rustFillBoard_ && rustFillBoard_->isChecked();
    const double fitScale = std::min(double(screenRegionW_) / plan.base.width(),
                                     double(screenRegionH_) / plan.base.height());
    const double scaleX = fillBoard ? double(screenRegionW_) / plan.base.width() : fitScale;
    const double scaleY = fillBoard ? double(screenRegionH_) / plan.base.height() : fitScale;
    const double offsetX = (screenRegionW_ - plan.base.width() * scaleX) * 0.5;
    const double offsetY = (screenRegionH_ - plan.base.height() * scaleY) * 0.5;
    const double contentW = plan.base.width() * scaleX;
    const double contentH = plan.base.height() * scaleY;

    // Keep the raster near one screen pixel per square-brush dab, with a hard
    // cell budget so large 4K signs do not consume unbounded time or memory.
    constexpr double kMaxRasterCells = 400000.0;
    const double budgetScale = std::min(1.0, std::sqrt(kMaxRasterCells / (contentW * contentH)));
    const int gridW = std::max(1, qRound(contentW * budgetScale));
    const int gridH = std::max(1, qRound(contentH * budgetScale));
    const double stepX = contentW / gridW;
    const double stepY = contentH / gridH;
    const QImage raster = plan.base.scaled(gridW, gridH, Qt::IgnoreAspectRatio,
                                           Qt::SmoothTransformation)
                              .convertToFormat(QImage::Format_RGB32);

    auto nearestPaletteIndex = [&plan](QRgb pixel) {
        int best = 0;
        qint64 bestDistance = std::numeric_limits<qint64>::max();
        for (int i = 0; i < plan.palette.size(); ++i) {
            const QColor& candidate = plan.palette[i];
            const qint64 dr = qRed(pixel) - candidate.red();
            const qint64 dg = qGreen(pixel) - candidate.green();
            const qint64 db = qBlue(pixel) - candidate.blue();
            const qint64 distance = dr * dr + dg * dg + db * db;
            if (distance < bestDistance) {
                bestDistance = distance;
                best = i;
            }
        }
        return best;
    };

    strokes.reserve(gridH * 8);
    for (int y = 0; y < gridH; ++y) {
        const QRgb* line = reinterpret_cast<const QRgb*>(raster.constScanLine(y));
        int runColor = -1;
        int runStart = 0;
        for (int x = 0; x <= gridW; ++x) {
            const int colorIndex = x < gridW ? nearestPaletteIndex(line[x]) : -1;
            if (colorIndex == runColor) continue;
            if (runColor >= 0) {
                const double screenX1 = offsetX + runStart * stepX;
                const double screenX2 = offsetX + x * stepX;
                const double screenY = offsetY + (y + 0.5) * stepY;
                Stroke stroke;
                stroke.x = float(((screenX1 + screenX2) * 0.5 - offsetX) / scaleX);
                stroke.y = float((screenY - offsetY) / scaleY);
                stroke.w = float((screenX2 - screenX1) / scaleX);
                stroke.h = float(stepY / scaleY);
                stroke.angle = 0.0f;
                stroke.color = plan.palette[runColor];
                stroke.pass = 1;
                stroke.shape = 0;
                stroke.paletteIndex = qint8(runColor);
                strokes.append(stroke);
            }
            runColor = colorIndex;
            runStart = x;
        }
    }
    return strokes;
}

void MainWindow::startRustDrawing() {
    if (!canvas_ || !canvas_->hasPlan() || !rustCalibrated_ || thinking_ ||
        (thinker_ && thinker_->isRunning()) || canvas_->isPainting() || canvas_->isPaused()) return;
#ifndef Q_OS_WIN
    QMessageBox::warning(this, QStringLiteral("Painter"),
                         QStringLiteral("Автоматический ввод в Rust поддерживается только в Windows."));
#else
    const auto answer = QMessageBox::warning(
        this, QStringLiteral("Автоматический ввод в Rust"),
        QStringLiteral("Painter будет управлять мышью и HEX-полем в Rust. "
                       "Для пиксельного режима заранее выбери квадратную кисть 1 px и интервал 0.01. "
                       "Убедись, что калибровка точная. Через 5 секунд переключись в игру. "
                       "Удерживай F10 для аварийной остановки. Автоматизация может "
                       "противоречить правилам игры/античита. Продолжить?"),
        QMessageBox::Ok | QMessageBox::Cancel, QMessageBox::Cancel);
    if (answer != QMessageBox::Ok) return;

    rustOwnerWindow_ = reinterpret_cast<quintptr>(winId());
    rustStrokeOrder_.clear();
    rustRasterStrokes_.clear();
    const PaintPlan& plan = canvas_->plan();
    if (rustPixelBrush_ && rustPixelBrush_->isChecked()) {
        phaseLbl_->setText(QStringLiteral("Готовлю пиксельные проходы для кисти 1 px…"));
        rustRasterStrokes_ = buildRustRasterStrokes();
    }
    const QVector<Stroke>& rustStrokes =
        (rustPixelBrush_ && rustPixelBrush_->isChecked()) ? rustRasterStrokes_ : plan.strokes;
    if (rustStrokes.isEmpty()) {
        QMessageBox::warning(this, QStringLiteral("Painter"),
                             QStringLiteral("Не удалось подготовить мазки для Rust."));
        return;
    }
    rustStrokeOrder_.reserve(rustStrokes.size());
    // Группируем по цвету: HEX меняется не перед каждым сегментом, а только
    // при переходе к очередному цвету палитры.
    for (int pass = 0; pass <= 1; ++pass) {
        for (int paletteIndex = 0; paletteIndex < plan.palette.size(); ++paletteIndex) {
            for (int i = 0; i < rustStrokes.size(); ++i) {
                const Stroke& stroke = rustStrokes[i];
                if (stroke.pass == pass && stroke.paletteIndex == paletteIndex)
                    rustStrokeOrder_.append(i);
            }
        }
        for (int i = 0; i < rustStrokes.size(); ++i) {
            const Stroke& stroke = rustStrokes[i];
            if (stroke.pass == pass && stroke.paletteIndex < 0) rustStrokeOrder_.append(i);
        }
    }
    rustStrokeIndex_ = 0;
    rustCurrentPalette_ = -1;
    rustWaitMs_ = 5000;
    rustWaitingForFocus_ = true;
    rustDrawingActive_ = true;
    rustClock_.start();
    rustTimer_->start();
    rustRunBtn_->setEnabled(false);
    rustFillBoard_->setEnabled(false);
    rustPixelBrush_->setEnabled(false);
    startBtn_->setEnabled(false);
    pauseBtn_->setEnabled(false);
    stopBtn_->setEnabled(true);
    progress_->setRange(0, rustStrokes.size());
    progress_->setFormat(QStringLiteral("%v / %m Rust мазков"));
    progress_->setValue(0);
    phaseLbl_->setText(QStringLiteral("Переключись в Rust за 5 секунд · F10 — стоп"));
    statusBar()->showMessage(QStringLiteral("Ожидаю окно Rust; F10 — аварийная остановка"), 6000);
#endif
}

void MainWindow::rustDrawingTick() {
#ifdef Q_OS_WIN
    if (!rustDrawingActive_ || !canvas_ || !canvas_->hasPlan()) {
        stopRustDrawing(false);
        return;
    }
    if (GetAsyncKeyState(VK_F10) & 0x8000) {
        stopRustDrawing(false);
        statusBar()->showMessage(QStringLiteral("Рисование в Rust остановлено клавишей F10"), 5000);
        return;
    }
    if (rustWaitingForFocus_) {
        if (rustClock_.elapsed() < rustWaitMs_) return;
        const HWND owner = reinterpret_cast<HWND>(rustOwnerWindow_);
        const HWND foreground = GetForegroundWindow();
        if (foreground == owner || !isRustForegroundWindow()) {
            stopRustDrawing(false);
            QMessageBox::warning(this, QStringLiteral("Painter"),
                                 QStringLiteral("Окно Rust не обнаружено на переднем плане. "
                                                "Проверь имя процесса и повтори запуск."));
            return;
        }
        rustTargetWindow_ = reinterpret_cast<quintptr>(foreground);
        rustWaitingForFocus_ = false;
        rustWaitMs_ = 0;
        rustClock_.restart();
    } else if (reinterpret_cast<quintptr>(GetForegroundWindow()) != rustTargetWindow_) {
        stopRustDrawing(false);
        return;
    }

    if (rustWaitMs_ > 0) {
        if (rustClock_.elapsed() < rustWaitMs_) return;
        rustWaitMs_ = 0;
    }

    const PaintPlan& plan = canvas_->plan();
    const QVector<Stroke>& rustStrokes =
        (rustPixelBrush_ && rustPixelBrush_->isChecked()) ? rustRasterStrokes_ : plan.strokes;
    if (rustStrokeIndex_ >= rustStrokeOrder_.size()) {
        stopRustDrawing(true);
        return;
    }
    const Stroke& stroke = rustStrokes[rustStrokeOrder_[rustStrokeIndex_]];
    const int paletteIndex = int(stroke.paletteIndex);
    if (paletteIndex >= 0 && paletteIndex < plan.palette.size() &&
        paletteIndex != rustCurrentPalette_) {
        const QString hex = colorToHex(plan.palette[paletteIndex]);
        if (!typeHexAt(QPoint(hexFieldX_, hexFieldY_), hex)) {
            stopRustDrawing(false);
            statusBar()->showMessage(QStringLiteral("Не удалось ввести HEX в Rust"), 6000);
            return;
        }
        rustCurrentPalette_ = paletteIndex;
        rustWaitMs_ = 80; // дать UI игры несколько кадров применить HEX-цвет
        rustClock_.restart();
        return;
    }

    const bool fillBoard = rustFillBoard_ && rustFillBoard_->isChecked();
    const double fitScale = std::min(double(screenRegionW_) / plan.base.width(),
                                     double(screenRegionH_) / plan.base.height());
    const double scaleX = fillBoard ? double(screenRegionW_) / plan.base.width() : fitScale;
    const double scaleY = fillBoard ? double(screenRegionH_) / plan.base.height() : fitScale;
    const double drawW = plan.base.width() * scaleX;
    const double drawH = plan.base.height() * scaleY;
    const double offsetX = (screenRegionW_ - drawW) / 2.0;
    const double offsetY = (screenRegionH_ - drawH) / 2.0;
    const double angleRad = stroke.angle * 3.14159265358979323846 / 180.0;
    const double dx = std::cos(angleRad) * stroke.w * scaleX * 0.5;
    const double dy = std::sin(angleRad) * stroke.w * scaleY * 0.5;
    const QPoint center(qRound(screenRegionX_ + offsetX + stroke.x * scaleX),
                        qRound(screenRegionY_ + offsetY + stroke.y * scaleY));
    const QPoint start(qBound(screenRegionX_, qRound(center.x() - dx),
                              screenRegionX_ + screenRegionW_ - 1),
                       qBound(screenRegionY_, qRound(center.y() - dy),
                              screenRegionY_ + screenRegionH_ - 1));
    const QPoint end(qBound(screenRegionX_, qRound(center.x() + dx),
                            screenRegionX_ + screenRegionW_ - 1),
                     qBound(screenRegionY_, qRound(center.y() + dy),
                            screenRegionY_ + screenRegionH_ - 1));
    if (!drawMouseStroke(start, end)) {
        stopRustDrawing(false);
        statusBar()->showMessage(QStringLiteral("Не удалось отправить мазок в Rust"), 6000);
        return;
    }

    ++rustStrokeIndex_;
    progress_->setValue(rustStrokeIndex_);
    const int strokesPerSecond = std::clamp(speedSlider_->value() / 67, 1, 60);
    rustWaitMs_ = std::max(1, 1000 / strokesPerSecond);
    rustClock_.restart();
#else
    stopRustDrawing(false);
#endif
}

void MainWindow::stopRustDrawing(bool completed) {
    if (!rustDrawingActive_ && !rustWaitingForFocus_) return;
#ifdef Q_OS_WIN
    releaseLeftButton();
#endif
    rustTimer_->stop();
    rustDrawingActive_ = false;
    rustWaitingForFocus_ = false;
    rustFillBoard_->setEnabled(true);
    rustPixelBrush_->setEnabled(true);
    rustRasterStrokes_.clear();
    rustWaitMs_ = 0;
    setUiState(false, false);
    if (completed) {
        phaseLbl_->setText(QStringLiteral("Rust: готово"));
        statusBar()->showMessage(QStringLiteral("Рисование в Rust завершено"), 0);
    } else {
        phaseLbl_->setText(QStringLiteral("Rust: остановлено"));
    }
}

void MainWindow::exportRustPlan() {
    if (!canvas_ || !canvas_->hasPlan() || screenRegionW_ <= 0 || screenRegionH_ <= 0) return;
    const PaintPlan& plan = canvas_->plan();
    if (plan.base.isNull()) return;
    QVector<Stroke> rasterStrokes;
    const QVector<Stroke>* exportStrokes = &plan.strokes;
    if (rustPixelBrush_ && rustPixelBrush_->isChecked()) {
        rasterStrokes = buildRustRasterStrokes();
        if (rasterStrokes.isEmpty()) return;
        exportStrokes = &rasterStrokes;
    }

    const QString path = QFileDialog::getSaveFileName(
        this, QStringLiteral("Экспорт координат для Rust"),
        QDir::homePath() + QStringLiteral("/rust_paint_plan.json"),
        QStringLiteral("JSON (*.json)"));
    if (path.isEmpty()) return;

    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly)) {
        QMessageBox::warning(this, QStringLiteral("Painter"),
                             QStringLiteral("Не удалось создать файл:\n%1").arg(path));
        return;
    }

    QJsonObject root;
    root[QStringLiteral("format")] = QStringLiteral("Painter Rust stroke map v2");
    root[QStringLiteral("coordinateSystem")] = QStringLiteral("Qt logical desktop pixels");
    QJsonObject target;
    target[QStringLiteral("x1")] = screenRegionX_;
    target[QStringLiteral("y1")] = screenRegionY_;
    target[QStringLiteral("x2")] = screenRegionX_ + screenRegionW_ - 1;
    target[QStringLiteral("y2")] = screenRegionY_ + screenRegionH_ - 1;
    target[QStringLiteral("width")] = screenRegionW_;
    target[QStringLiteral("height")] = screenRegionH_;
    root[QStringLiteral("target")] = target;
    QJsonObject hexInput;
    hexInput[QStringLiteral("x")] = hexFieldX_;
    hexInput[QStringLiteral("y")] = hexFieldY_;
    hexInput[QStringLiteral("format")] = QStringLiteral("RRGGBB without #");
    root[QStringLiteral("hexInput")] = hexInput;
    root[QStringLiteral("imageWidth")] = plan.base.width();
    root[QStringLiteral("imageHeight")] = plan.base.height();
    root[QStringLiteral("strokeCount")] = exportStrokes->size();
    const bool fillBoard = rustFillBoard_ && rustFillBoard_->isChecked();
    const double fitScale = std::min(double(screenRegionW_) / plan.base.width(),
                                     double(screenRegionH_) / plan.base.height());
    const double scaleX = fillBoard ? double(screenRegionW_) / plan.base.width() : fitScale;
    const double scaleY = fillBoard ? double(screenRegionH_) / plan.base.height() : fitScale;
    const double drawW = plan.base.width() * scaleX;
    const double drawH = plan.base.height() * scaleY;
    const double offsetX = (screenRegionW_ - drawW) / 2.0;
    const double offsetY = (screenRegionH_ - drawH) / 2.0;
    root[QStringLiteral("mapping")] = fillBoard ? QStringLiteral("stretch-to-fill")
                                                  : QStringLiteral("fit-inside");
    QJsonObject mappedContent;
    mappedContent[QStringLiteral("x")] = screenRegionX_ + offsetX;
    mappedContent[QStringLiteral("y")] = screenRegionY_ + offsetY;
    mappedContent[QStringLiteral("width")] = drawW;
    mappedContent[QStringLiteral("height")] = drawH;
    root[QStringLiteral("mappedContent")] = mappedContent;

    QByteArray prefix = QJsonDocument(root).toJson(QJsonDocument::Compact);
    if (!prefix.isEmpty() && prefix.endsWith('}')) prefix.chop(1);
    prefix += ",\"strokes\":[";
    if (file.write(prefix) != prefix.size()) {
        file.cancelWriting();
        QMessageBox::warning(this, QStringLiteral("Painter"),
                             QStringLiteral("Не удалось записать файл."));
        return;
    }

    for (int i = 0; i < exportStrokes->size(); ++i) {
        const Stroke& stroke = (*exportStrokes)[i];
        QJsonObject item;
        const double angleRad = stroke.angle * 3.14159265358979323846 / 180.0;
        const double axisX = std::cos(angleRad) * scaleX;
        const double axisY = std::sin(angleRad) * scaleY;
        const double normalX = -std::sin(angleRad) * scaleX;
        const double normalY = std::cos(angleRad) * scaleY;
        item[QStringLiteral("x")] = screenRegionX_ + offsetX + stroke.x * scaleX;
        item[QStringLiteral("y")] = screenRegionY_ + offsetY + stroke.y * scaleY;
        item[QStringLiteral("width")] = stroke.w * std::hypot(axisX, axisY);
        item[QStringLiteral("height")] = stroke.h * std::hypot(normalX, normalY);
        item[QStringLiteral("angleDegrees")] = std::atan2(axisY, axisX) * 180.0 /
                                                3.14159265358979323846;
        const int paletteIndex = int(stroke.paletteIndex);
        item[QStringLiteral("hex")] = paletteIndex >= 0 && paletteIndex < plan.palette.size()
                                           ? colorToHex(plan.palette[paletteIndex])
                                           : colorToHex(stroke.color);
        item[QStringLiteral("paletteIndex")] = paletteIndex;
        item[QStringLiteral("shape")] = int(stroke.shape);
        item[QStringLiteral("layer")] = int(stroke.pass);
        const QByteArray encoded = QJsonDocument(item).toJson(QJsonDocument::Compact);
        if ((i > 0 && file.write(",", 1) != 1) || file.write(encoded) != encoded.size()) {
            file.cancelWriting();
            QMessageBox::warning(this, QStringLiteral("Painter"),
                                 QStringLiteral("Не удалось записать файл."));
            return;
        }
    }
    if (file.write("]}", 2) != 2 || !file.commit()) {
        QMessageBox::warning(this, QStringLiteral("Painter"),
                             QStringLiteral("Не удалось завершить запись файла."));
        return;
    }
    statusBar()->showMessage(QStringLiteral("План (%1 сегментов) сохранён: %2")
                                 .arg(exportStrokes->size()).arg(path), 6000);
}

void MainWindow::editPaletteHex(int index, QLineEdit* edit) {
    if (!canvas_ || !canvas_->hasPlan() || !edit) return;
    if (index < 0 || index >= canvas_->palette().size()) return;
    if (!edit->hasAcceptableInput()) {
        edit->setText(colorToHex(canvas_->palette()[index]));
        return;
    }
    const QColor color(QStringLiteral("#") + edit->text());
    if (!color.isValid()) {
        edit->setText(colorToHex(canvas_->palette()[index]));
        return;
    }

    if (canvas_->palette()[index] == color) return;
    canvas_->setPaletteColor(index, color);
    edit->setText(colorToHex(color));
    edit->setCursorPosition(0);
    if (index < paletteSwatches_.size()) {
        paletteSwatches_[index]->setStyleSheet(
            QStringLiteral("background-color:#%1;border:1px solid #3a3d49;border-radius:4px;")
                .arg(colorToHex(color)));
    }
    progress_->setRange(0, canvas_->total());
    progress_->setFormat(QStringLiteral("%v / %m мазков"));
    progress_->setValue(0);
    phaseLbl_->setText(QStringLiteral("Перерисовываю с новой палитрой…"));
    paintTimer_.restart();
    setUiState(false, true);
    statusBar()->showMessage(QStringLiteral("HEX обновлён; перерисовываю мазки…"), 4000);
    canvas_->startPainting(speedSlider_->value());
}

// ---------------------------------------------------------------- пресеты

QString MainWindow::presetsDir() const {
    return QCoreApplication::applicationDirPath() + QStringLiteral("/presets");
}

bool MainWindow::seedDefaultPresets() {
    QDir d(presetsDir());
    if (!d.mkpath(QStringLiteral("."))) return false;

    Settings a;
    a.width = 1280; a.height = 720; a.quality = 1;
    Settings b;
    b.width = 1080; b.height = 1080; b.cropMode = 1; b.paletteSize = 16;
    b.quality = 1; b.seed = 7;
    Settings c;
    c.width = 1080; c.height = 1920; c.quality = 2; c.coverage = 130;
    c.strokeSize = 85; c.seed = 99;
    Settings rust;
    rust.width = 1920; rust.height = 1080; rust.paletteSize = 14;
    rust.quality = 0; rust.coverage = 80; rust.strokeSize = 120;
    rust.speed = 4000; rust.seed = 2025;
    Settings rustFast;
    // Lower resolution, fewer colors and lower coverage reduce game input count.
    rustFast.width = 1280; rustFast.height = 720; rustFast.paletteSize = 12;
    rustFast.quality = 0; rustFast.coverage = 70; rustFast.strokeSize = 100;
    rustFast.speed = 4000; rustFast.seed = 2025;

    const QVector<QPair<QString, Settings>> defs = {
        {QStringLiteral("Классика 16:9"), a},
        {QStringLiteral("Квадрат 1:1"), b},
        {QStringLiteral("Вертикаль 9:16"), c},
        {QStringLiteral("Rust — игровой кадр"), rust},
        {QStringLiteral("Rust — быстрее"), rustFast},
    };
    bool created = false;
    for (const auto& pr : defs) {
        const QString path = presetsDir() + QLatin1Char('/') + pr.first + QStringLiteral(".json");
        if (QFileInfo::exists(path)) continue; // пользовательские и существующие пресеты не трогаем
        QFile f(path);
        if (f.open(QIODevice::WriteOnly) &&
            f.write(QJsonDocument(settingsToJson(pr.second)).toJson()) >= 0) {
            created = true;
        }
    }
    return created;
}

void MainWindow::refreshPresets(const QString& select) {
    QDir d(presetsDir());
    d.mkpath(QStringLiteral("."));
    const QStringList files = d.entryList({QStringLiteral("*.json")}, QDir::Files, QDir::Name);

    presetCombo_->blockSignals(true);
    presetCombo_->clear();
    for (const QString& f : files) {
        presetCombo_->addItem(QFileInfo(f).completeBaseName());
    }
    int idx = 0;
    if (!select.isEmpty()) idx = presetCombo_->findText(select);
    if (idx < 0) idx = 0;
    if (idx < presetCombo_->count()) presetCombo_->setCurrentIndex(idx);
    presetCombo_->blockSignals(false);
    presetCombo_->setEnabled(presetCombo_->count() > 0);

    const QString name = presetCombo_->currentText();
    if (!name.isEmpty()) loadPreset(name);
}

void MainWindow::loadPreset(const QString& name) {
    if (name.isEmpty()) return;
    QFile f(presetsDir() + QLatin1Char('/') + name + QStringLiteral(".json"));
    if (!f.open(QIODevice::ReadOnly)) return;
    const QJsonDocument doc = QJsonDocument::fromJson(f.readAll());
    if (!doc.isObject()) return;
    applySettings(settingsFromJson(doc.object()));
    statusBar()->showMessage(QStringLiteral("Пресет «%1» применён").arg(name), 3000);
}

void MainWindow::savePreset() {
    bool ok = false;
    QString name = QInputDialog::getText(this, QStringLiteral("Сохранить пресет"),
                                         QStringLiteral("Имя пресета:"),
                                         QLineEdit::Normal,
                                         QStringLiteral("Мой пресет"), &ok)
                       .trimmed();
    if (!ok || name.isEmpty()) return;
    name.replace(QRegularExpression(QStringLiteral("[\\\\/:*?\"<>|]")), QStringLiteral("_"));

    QFile f(presetsDir() + QLatin1Char('/') + name + QStringLiteral(".json"));
    if (!f.open(QIODevice::WriteOnly)) {
        QMessageBox::warning(this, QStringLiteral("Painter"),
                             QStringLiteral("Не удалось сохранить пресет"));
        return;
    }
    f.write(QJsonDocument(settingsToJson(readSettings())).toJson());
    refreshPresets(name);
    statusBar()->showMessage(QStringLiteral("Пресет «%1» сохранён").arg(name), 4000);
}

void MainWindow::deletePreset() {
    const QString name = presetCombo_->currentText();
    if (name.isEmpty()) return;
    if (QMessageBox::question(this, QStringLiteral("Удалить пресет"),
                              QStringLiteral("Удалить «%1»?").arg(name)) != QMessageBox::Yes) {
        return;
    }
    QFile::remove(presetsDir() + QLatin1Char('/') + name + QStringLiteral(".json"));
    refreshPresets();
    statusBar()->showMessage(QStringLiteral("Пресет удалён"), 3000);
}

// ---------------------------------------------------------------- обдумывание / рисование

void MainWindow::onThinkerProgress(int pct, const QString& phase) {
    if (ignoreNextThinkerFinished_) return;
    progress_->setValue(pct);
    phaseLbl_->setText(phase);
}

void MainWindow::onThinkerFinished() {
    if (ignoreNextThinkerFinished_) {
        ignoreNextThinkerFinished_ = false;
        return;
    }
    if (thinker_->isRunning()) return; // уже запущен новый цикл — этот устарел
    thinking_ = false;
    const PaintPlan& plan = thinker_->plan();
    if (!plan.valid) {
        setUiState(false, false);
        progress_->setRange(0, 100);
        progress_->setFormat(QStringLiteral("%p%"));
        progress_->setValue(0);
        phaseLbl_->setText(QStringLiteral("Остановлено"));
        return;
    }

    thinkMs_ = thinkTimer_.elapsed();
    buildPaletteRows(plan.palette);
    if (chkBg_->isChecked()) bgEdit_->setText(colorToHex(plan.bgColor));

    canvas_->setPlan(plan);
    paintTimer_.restart();
    progress_->setRange(0, plan.strokes.size());
    progress_->setFormat(QStringLiteral("%v / %m мазков"));
    progress_->setValue(0);
    phaseLbl_->setText(QStringLiteral("Рисует..."));
    setUiState(false, true);
    statusBar()->showMessage(
        QStringLiteral("Обдумывание %1 с — рисую %2 мазков...")
            .arg(thinkMs_ / 1000.0, 0, 'f', 2)
            .arg(plan.strokes.size()),
        0);
    canvas_->startPainting(speedSlider_->value());
}

void MainWindow::onPaintProgress(int painted, int total) {
    Q_UNUSED(total);
    progress_->setValue(painted);
}

void MainWindow::onPaintingFinished() {
    const qint64 paintMs = paintTimer_.elapsed();
    setUiState(false, false);
    progress_->setValue(progress_->maximum());
    phaseLbl_->setText(QStringLiteral("Готово!"));
    statusBar()->showMessage(
        QStringLiteral("Готово: обдумывание %1 с, рисование %2 с, мазков %3")
            .arg(thinkMs_ / 1000.0, 0, 'f', 2)
            .arg(paintMs / 1000.0, 0, 'f', 2)
            .arg(canvas_->total()),
        0);
}

void MainWindow::setUiState(bool thinking, bool painting) {
    startBtn_->setEnabled(!thinking && !painting);
    pauseBtn_->setEnabled(painting);
    pauseBtn_->setText(QStringLiteral("⏸ Пауза"));
    stopBtn_->setEnabled(thinking || painting);
    exportBtn_->setEnabled(canvas_->hasPlan());
    const bool rustReady = canvas_->hasPlan() && rustCalibrated_ &&
                           screenRegionW_ > 0 && screenRegionH_ > 0 && !thinking && !painting &&
                           !rustDrawingActive_ && !rustWaitingForFocus_;
    exportRustPlanBtn_->setEnabled(canvas_->hasPlan() && screenRegionW_ > 0 && screenRegionH_ > 0);
    rustRunBtn_->setEnabled(rustReady);
    presetCombo_->setEnabled(!thinking && !painting);
}

void MainWindow::buildPaletteRows(const QVector<QColor>& palette) {
    while (QLayoutItem* it = paletteLayout_->takeAt(0)) {
        delete it->widget();
        delete it;
    }
    paletteEdits_.clear();
    paletteSwatches_.clear();

    auto* hint = new QLabel(palette.isEmpty()
                                ? QStringLiteral("Появится после обдумывания. «Copy» — копировать HEX.")
                                : QStringLiteral("%1 цвет(ов). «Copy» — копировать HEX.")
                                      .arg(palette.size()));
    hint->setObjectName(QStringLiteral("hint"));
    hint->setWordWrap(true);
    paletteLayout_->addWidget(hint);

    for (int paletteIndex = 0; paletteIndex < palette.size(); ++paletteIndex) {
        const QColor& c = palette[paletteIndex];
        const QString hex = colorToHex(c);
        auto* row = new QWidget;
        auto* h = new QHBoxLayout(row);
        h->setContentsMargins(0, 0, 0, 0);
        h->setSpacing(6);

        auto* sw = new QLabel;
        sw->setFixedSize(24, 24);
        sw->setStyleSheet(QStringLiteral("background-color:#%1;border:1px solid #3a3d49;"
                                         "border-radius:4px;")
                              .arg(hex));

        auto* ed = new QLineEdit(hex);
        ed->setInputMask(QStringLiteral(">HHHHHH"));
        ed->setCursorPosition(0);
        ed->setAlignment(Qt::AlignCenter);
        ed->setToolTip(QStringLiteral("Измените HEX — палитра будет перерисована"));
        connect(ed, &QLineEdit::editingFinished, this,
                [this, paletteIndex, ed]() { editPaletteHex(paletteIndex, ed); });

        auto* cp = new QPushButton(QStringLiteral("Copy"));
        cp->setFixedWidth(50);
        cp->setToolTip(QStringLiteral("Скопировать текущий HEX"));
        connect(cp, &QPushButton::clicked, this, [this, ed]() {
            const QString currentHex = ed->text().trimmed().toUpper();
            QApplication::clipboard()->setText(currentHex);
            statusBar()->showMessage(QStringLiteral("Скопировано: %1").arg(currentHex), 3000);
        });

        h->addWidget(sw);
        h->addWidget(ed, 1);
        h->addWidget(cp);
        paletteLayout_->addWidget(row);
        paletteEdits_.append(ed);
        paletteSwatches_.append(sw);
    }
    paletteLayout_->addStretch(1);
}

// ---------------------------------------------------------------- drag & drop, закрытие

void MainWindow::dragEnterEvent(QDragEnterEvent* e) {
    const auto urls = e->mimeData()->urls();
    for (const QUrl& u : urls) {
        if (u.isLocalFile() && QImageReader(u.toLocalFile()).canRead()) {
            e->acceptProposedAction();
            return;
        }
    }
}

void MainWindow::dropEvent(QDropEvent* e) {
    const auto urls = e->mimeData()->urls();
    for (const QUrl& u : urls) {
        if (u.isLocalFile() && QImageReader(u.toLocalFile()).canRead()) {
            loadImage(u.toLocalFile());
            e->acceptProposedAction();
            return;
        }
    }
}

void MainWindow::closeEvent(QCloseEvent* e) {
    if (rustDrawingActive_ || rustWaitingForFocus_) stopRustDrawing(false);
    if (thinker_ && thinker_->isRunning()) {
        thinker_->requestInterruption();
        thinker_->wait();
    }
    thinking_ = false;
    if (canvas_) canvas_->stopPainting();
    QMainWindow::closeEvent(e);
}

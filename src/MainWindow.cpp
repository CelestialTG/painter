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
#include <functional>
#include <utility>

namespace {

class ScreenRegionOverlay final : public QWidget {
public:
    ScreenRegionOverlay(const QRect& desktop, std::function<void(const QRect&)> selected,
                        QWidget* owner)
        : QWidget(owner, Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint | Qt::Tool),
          selected_(std::move(selected)) {
        setGeometry(desktop);
        setAttribute(Qt::WA_TranslucentBackground);
        setMouseTracking(true);
        setFocusPolicy(Qt::StrongFocus);
        setCursor(Qt::CrossCursor);
        setWindowTitle(QStringLiteral("Выбор области экрана"));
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
        p.setBrush(QColor(25, 28, 36, 220));
        const QRect banner(24, 24, std::min(560, width() - 48), 46);
        p.drawRoundedRect(banner, 8, 8);
        p.drawText(banner.adjusted(12, 0, -8, 0), Qt::AlignVCenter | Qt::AlignLeft,
                   QStringLiteral("Перетащите мышью прямоугольник области Rust · Esc — отмена"));
        if (selecting_) {
            const QRect r = QRect(mapFromGlobal(start_), mapFromGlobal(current_)).normalized();
            p.setPen(QPen(QColor(255, 210, 80), 2, Qt::DashLine));
            p.setBrush(QColor(255, 210, 80, 36));
            p.drawRect(r);
            p.setPen(Qt::white);
            p.drawText(QPointF(r.topLeft() + QPoint(4, -6)),
                       QStringLiteral("%1 × %2").arg(r.width()).arg(r.height()));
        }
    }

    void mousePressEvent(QMouseEvent* e) override {
        if (e->button() != Qt::LeftButton) return;
        start_ = mapToGlobal(e->pos());
        current_ = start_;
        selecting_ = true;
        update();
    }

    void mouseMoveEvent(QMouseEvent* e) override {
        if (!selecting_) return;
        current_ = mapToGlobal(e->pos());
        update();
    }

    void mouseReleaseEvent(QMouseEvent* e) override {
        if (!selecting_ || e->button() != Qt::LeftButton) return;
        current_ = mapToGlobal(e->pos());
        const QRect chosen = QRect(start_, current_).normalized();
        selecting_ = false;
        if (chosen.width() >= 2 && chosen.height() >= 2 && selected_) selected_(chosen);
        close();
        deleteLater();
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
    std::function<void(const QRect&)> selected_;
    QPoint start_;
    QPoint current_;
    bool selecting_ = false;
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
    setWindowTitle(QStringLiteral("Painter — живопись по картинке"));
    resize(1360, 880);
    setAcceptDrops(true);

    thinker_ = new Thinker(this);
    connect(thinker_, &Thinker::progress, this, &MainWindow::onThinkerProgress);
    connect(thinker_, &QThread::finished, this, &MainWindow::onThinkerFinished);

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
    auto* selectAreaBtn = new QPushButton(QStringLiteral("Выбрать область на экране…"));
    screenRegionLbl_ = new QLabel(QStringLiteral("Область не выбрана"));
    screenRegionLbl_->setObjectName(QStringLiteral("hint"));
    screenRegionLbl_->setWordWrap(true);
    exportRustPlanBtn_ = new QPushButton(QStringLiteral("Экспорт плана для Rust (JSON)"));
    exportRustPlanBtn_->setEnabled(false);
    connect(selectAreaBtn, &QPushButton::clicked, this, &MainWindow::selectScreenRegion);
    connect(exportRustPlanBtn_, &QPushButton::clicked, this, &MainWindow::exportRustPlan);
    rustLayout->addWidget(selectAreaBtn);
    rustLayout->addWidget(screenRegionLbl_);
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

    if (thinking_ || (thinker_ && thinker_->isRunning()) ||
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

void MainWindow::selectScreenRegion() {
    QRect desktop;
    for (QScreen* screen : QGuiApplication::screens()) {
        desktop = desktop.isNull() ? screen->geometry() : desktop.united(screen->geometry());
    }
    if (desktop.isNull()) {
        QMessageBox::warning(this, QStringLiteral("Painter"),
                             QStringLiteral("Не удалось определить геометрию экранов."));
        return;
    }

    new ScreenRegionOverlay(desktop, [this](const QRect& area) {
        screenRegionX_ = area.x();
        screenRegionY_ = area.y();
        screenRegionW_ = area.width();
        screenRegionH_ = area.height();
        screenRegionLbl_->setText(
            QStringLiteral("Экранные координаты: X:%1  Y:%2  ·  %3 × %4 лог. px")
                .arg(screenRegionX_).arg(screenRegionY_)
                .arg(screenRegionW_).arg(screenRegionH_));
        exportRustPlanBtn_->setEnabled(canvas_ && canvas_->hasPlan());
        statusBar()->showMessage(QStringLiteral("Область Rust выбрана (%1×%2)")
                                     .arg(screenRegionW_).arg(screenRegionH_), 4000);
    }, this);
}

void MainWindow::exportRustPlan() {
    if (!canvas_ || !canvas_->hasPlan() || screenRegionW_ <= 0 || screenRegionH_ <= 0) return;
    const PaintPlan& plan = canvas_->plan();
    if (plan.base.isNull()) return;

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
    root[QStringLiteral("format")] = QStringLiteral("Painter Rust stroke map v1");
    root[QStringLiteral("coordinateSystem")] = QStringLiteral("Qt logical desktop pixels");
    QJsonObject target;
    target[QStringLiteral("x1")] = screenRegionX_;
    target[QStringLiteral("y1")] = screenRegionY_;
    target[QStringLiteral("x2")] = screenRegionX_ + screenRegionW_ - 1;
    target[QStringLiteral("y2")] = screenRegionY_ + screenRegionH_ - 1;
    target[QStringLiteral("width")] = screenRegionW_;
    target[QStringLiteral("height")] = screenRegionH_;
    root[QStringLiteral("target")] = target;
    root[QStringLiteral("imageWidth")] = plan.base.width();
    root[QStringLiteral("imageHeight")] = plan.base.height();
    root[QStringLiteral("strokeCount")] = plan.strokes.size();
    const double scale = std::min(double(screenRegionW_) / plan.base.width(),
                                  double(screenRegionH_) / plan.base.height());
    const double drawW = plan.base.width() * scale;
    const double drawH = plan.base.height() * scale;
    const double offsetX = (screenRegionW_ - drawW) / 2.0;
    const double offsetY = (screenRegionH_ - drawH) / 2.0;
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

    for (int i = 0; i < plan.strokes.size(); ++i) {
        const Stroke& stroke = plan.strokes[i];
        QJsonObject item;
        item[QStringLiteral("x")] = screenRegionX_ + offsetX + stroke.x * scale;
        item[QStringLiteral("y")] = screenRegionY_ + offsetY + stroke.y * scale;
        item[QStringLiteral("width")] = stroke.w * scale;
        item[QStringLiteral("height")] = stroke.h * scale;
        item[QStringLiteral("angleDegrees")] = stroke.angle;
        item[QStringLiteral("hex")] = colorToHex(stroke.color);
        item[QStringLiteral("paletteIndex")] = int(stroke.paletteIndex);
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
    statusBar()->showMessage(QStringLiteral("План (%1 мазков) сохранён: %2")
                                 .arg(plan.strokes.size()).arg(path), 6000);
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
    rust.width = 1920; rust.height = 1080; rust.paletteSize = 16;
    rust.quality = 2; rust.coverage = 115; rust.strokeSize = 75;
    rust.speed = 1400; rust.seed = 2025;

    const QVector<QPair<QString, Settings>> defs = {
        {QStringLiteral("Классика 16:9"), a},
        {QStringLiteral("Квадрат 1:1"), b},
        {QStringLiteral("Вертикаль 9:16"), c},
        {QStringLiteral("Rust — игровой кадр"), rust},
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
    exportRustPlanBtn_->setEnabled(canvas_->hasPlan() && screenRegionW_ > 0 && screenRegionH_ > 0);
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
    if (thinker_ && thinker_->isRunning()) {
        thinker_->requestInterruption();
        thinker_->wait();
    }
    thinking_ = false;
    if (canvas_) canvas_->stopPainting();
    QMainWindow::closeEvent(e);
}

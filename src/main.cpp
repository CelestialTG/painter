#include "MainWindow.h"
#include "Pipeline.h"

#include <QApplication>
#include <QCoreApplication>
#include <QElapsedTimer>
#include <QDir>
#include <QPainter>
#include <QLinearGradient>

#include <cstdio>

namespace {

const char* kDarkQss = R"(
QMainWindow { background:#17181d; }
QWidget { color:#e8e8ee; font-size:13px; }
QGroupBox { border:1px solid #2e313b; border-radius:8px; margin-top:12px;
            padding-top:10px; font-weight:bold; color:#aeb3c4; }
QGroupBox::title { subcontrol-origin:margin; left:8px; padding:0 5px; }
QLineEdit, QSpinBox, QComboBox {
    background:#22242c; border:1px solid #343743; border-radius:5px;
    padding:3px 6px; selection-background-color:#4f7cff; selection-color:#ffffff;
}
QLineEdit:disabled, QSpinBox:disabled, QComboBox:disabled { color:#777a85; background:#1c1e24; }
QComboBox QAbstractItemView { background:#22242c; border:1px solid #343743;
    selection-background-color:#4f7cff; selection-color:#ffffff; }
QPushButton { background:#262933; border:1px solid #383c49; border-radius:6px;
              padding:6px 12px; }
QPushButton:hover { background:#2f3341; }
QPushButton:pressed { background:#20232c; }
QPushButton:disabled { color:#6a6d78; background:#1e2027; border-color:#2b2e38; }
QPushButton#primary { background:#4f7cff; border-color:#5f8aff; font-weight:bold; }
QPushButton#primary:hover { background:#6690ff; }
QPushButton#primary:disabled { background:#2c3550; border-color:#333c58; color:#8b93ab; }
QCheckBox { spacing:6px; }
QCheckBox::indicator { width:16px; height:16px; border:1px solid #454a59;
    border-radius:4px; background:#22242c; }
QCheckBox::indicator:checked { background:#4f7cff; border-color:#5f8aff; }
QProgressBar { background:#22242c; border:1px solid #343743; border-radius:5px;
    text-align:center; height:18px; color:#e8e8ee; }
QProgressBar::chunk { background:#4f7cff; border-radius:4px; }
QSlider::groove:horizontal { height:6px; background:#22242c; border-radius:3px; }
QSlider::sub-page:horizontal { background:#4f7cff; border-radius:3px; }
QSlider::handle:horizontal { width:14px; height:14px; margin:-5px 0;
    border-radius:7px; background:#cfd4e4; }
QStatusBar { background:#141519; color:#9aa0b0; }
QToolTip { background:#262933; color:#e8e8ee; border:1px solid #383c49; padding:3px; }
QLabel#hint { color:#8b90a0; font-size:12px; }
QLabel#preview { border:1px solid #343743; border-radius:6px; background:#101116;
    color:#6a6d78; }
QScrollArea { border:none; background:transparent; }
)";

int runSelfTest() {
    // Тестовая картинка: градиент + фигуры
    QImage img(1200, 800, QImage::Format_RGB32);
    {
        QPainter p(&img);
        QLinearGradient g(0, 0, 1200, 800);
        g.setColorAt(0.0, QColor(30, 60, 140));
        g.setColorAt(0.5, QColor(200, 120, 60));
        g.setColorAt(1.0, QColor(20, 140, 90));
        p.fillRect(img.rect(), g);
        p.setPen(Qt::NoPen);
        p.setBrush(QColor(240, 220, 80));
        p.drawEllipse(QRect(300, 180, 260, 260));
        p.setBrush(QColor(220, 60, 70));
        p.drawRect(QRect(700, 450, 320, 200));
        p.setBrush(QColor(250, 250, 250));
        p.drawEllipse(QRect(850, 100, 140, 140));
        p.setBrush(QColor(15, 15, 25));
        p.drawEllipse(QRect(150, 550, 300, 180));
    }

    Settings s;
    s.width = 1200;
    s.height = 800;

    qint64 times[3] = {0, 0, 0};
    PaintPlan plan1;
    for (int q = 0; q < 3; ++q) {
        s.quality = q;
        Thinker th;
        th.configure(img, s);
        QElapsedTimer t;
        t.start();
        th.start();
        th.wait();
        times[q] = t.elapsed();
        if (q == 1) plan1 = th.plan(); // обычное качество — для картинки
    }

    const PaintPlan& plan = plan1;
    if (!plan.valid || plan.strokes.isEmpty() || plan.palette.size() < 2) {
        std::printf("SELFTEST FAIL: plan invalid or empty\n");
        std::fflush(stdout);
        return 1;
    }

    QImage out = plan.base.copy();
    QPainter p(&out);
    p.setRenderHint(QPainter::Antialiasing, true);
    for (const Stroke& st : plan.strokes) drawStroke(p, st);
    p.end();

    const QString path = QDir::current().filePath(QStringLiteral("selftest.png"));
    if (!out.save(path, "PNG")) {
        std::printf("SELFTEST FAIL: cannot save %s\n", qPrintable(path));
        std::fflush(stdout);
        return 1;
    }
    std::printf("SELFTEST OK THINK_MS_FAST=%lld THINK_MS_NORMAL=%lld THINK_MS_HIGH=%lld "
                "STROKES=%d PALETTE=%d BG=#%s SAVED=%s\n",
                static_cast<long long>(times[0]), static_cast<long long>(times[1]),
                static_cast<long long>(times[2]), int(plan.strokes.size()),
                int(plan.palette.size()), qPrintable(colorToHex(plan.bgColor)),
                qPrintable(path));
    std::fflush(stdout);
    return 0;
}

} // namespace

int main(int argc, char** argv) {
    for (int i = 1; i < argc; ++i) {
        if (qstrcmp(argv[i], "--selftest") == 0) {
            // QCoreApplication нужна в том числе для загрузки image I/O plugins.
            QCoreApplication app(argc, argv);
            return runSelfTest();
        }
    }

    QApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("Painter"));
    app.setStyle(QStringLiteral("Fusion"));
    app.setStyleSheet(QString::fromUtf8(kDarkQss));

    MainWindow w;
    w.show();
    return app.exec();
}

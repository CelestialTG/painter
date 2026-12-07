#include "PaintCanvas.h"

#include <QPainter>
#include <QPaintEvent>
#include <QRectF>

#include <algorithm>
#include <cmath>

PaintCanvas::PaintCanvas(QWidget* parent) : QWidget(parent) {
    timer_ = new QTimer(this);
    timer_->setInterval(16);
    connect(timer_, &QTimer::timeout, this, &PaintCanvas::tick);
    setMinimumSize(420, 320);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
}

void PaintCanvas::setPlan(const PaintPlan& plan) {
    plan_ = plan;
    canvas_ = plan.valid ? plan.base.copy() : QImage();
    idx_ = 0;
    acc_ = 0;
    paused_ = false;
    timer_->stop();
    update();
    emit paintProgress(0, plan_.strokes.size());
}

void PaintCanvas::setPaletteColor(int index, const QColor& color) {
    if (!plan_.valid || !color.isValid() || index < 0 || index >= plan_.palette.size()) return;
    plan_.palette[index] = color;
    for (Stroke& stroke : plan_.strokes) {
        if (stroke.paletteIndex == index) {
            stroke.color = QColor(color.red(), color.green(), color.blue(), stroke.color.alpha());
        }
    }
    timer_->stop();
    paused_ = false;
    idx_ = 0;
    acc_ = 0;
    canvas_ = plan_.base.copy();
    update();
    emit paintProgress(0, plan_.strokes.size());
}

void PaintCanvas::startPainting(double strokesPerSecond) {
    if (!plan_.valid) return;
    rate_ = std::max(10.0, strokesPerSecond);
    if (idx_ >= plan_.strokes.size()) {
        idx_ = 0;
        canvas_ = plan_.base.copy();
    }
    paused_ = false;
    acc_ = 0;
    tickClock_.start();
    timer_->start();
    update();
}

void PaintCanvas::pausePainting() {
    timer_->stop();
    paused_ = true;
}

void PaintCanvas::resumePainting() {
    if (!plan_.valid || idx_ >= plan_.strokes.size()) return;
    paused_ = false;
    tickClock_.start();
    timer_->start();
}

void PaintCanvas::stopPainting() {
    timer_->stop();
    paused_ = false;
    idx_ = 0;
    acc_ = 0;
    if (plan_.valid) canvas_ = plan_.base.copy();
    update();
    emit paintProgress(0, plan_.strokes.size());
}

void PaintCanvas::setRate(double strokesPerSecond) {
    rate_ = std::max(10.0, strokesPerSecond);
}

bool PaintCanvas::exportPng(const QString& path) const {
    if (canvas_.isNull()) return false;
    return canvas_.save(path, "PNG");
}

void PaintCanvas::tick() {
    if (!plan_.valid) {
        timer_->stop();
        return;
    }
    // QTimer может срабатывать реже 16 ms, если UI занят. Используем фактическое
    // время и ограничиваем catch-up, чтобы после паузы окна не блокировать UI.
    const qint64 elapsedMs = tickClock_.isValid() ? tickClock_.restart() : 16;
    acc_ += rate_ * (std::min<qint64>(elapsedMs, 250) / 1000.0);
    int n = int(acc_);
    acc_ -= n;

    if (n > 0) {
        QPainter p(&canvas_);
        p.setRenderHint(QPainter::Antialiasing, true);
        QRectF dirtyImage;
        bool hasDirty = false;
        while (n-- > 0 && idx_ < plan_.strokes.size()) {
            const Stroke& stroke = plan_.strokes[idx_];
            drawStroke(p, stroke);
            const qreal radius = std::sqrt(double(stroke.w) * stroke.w +
                                           double(stroke.h) * stroke.h) * 0.5 + 2.0;
            const QRectF bounds(stroke.x - radius, stroke.y - radius,
                                radius * 2.0, radius * 2.0);
            dirtyImage = hasDirty ? dirtyImage.united(bounds) : bounds;
            hasDirty = true;
            ++idx_;
        }
        p.end();

        if (hasDirty) {
            const qreal availW = width() - 16.0;
            const qreal availH = height() - 16.0;
            const qreal scale = std::min(availW / canvas_.width(), availH / canvas_.height());
            if (scale > 0.0) {
                const qreal offsetX = (width() - canvas_.width() * scale) / 2.0;
                const qreal offsetY = (height() - canvas_.height() * scale) / 2.0;
                const QRect dirtyWidget = QRectF(offsetX + dirtyImage.x() * scale,
                                                  offsetY + dirtyImage.y() * scale,
                                                  dirtyImage.width() * scale,
                                                  dirtyImage.height() * scale)
                                              .toAlignedRect().adjusted(-2, -2, 2, 2)
                                              .intersected(rect());
                update(dirtyWidget);
            } else {
                update();
            }
        }
        emit paintProgress(idx_, plan_.strokes.size());
    }

    if (idx_ >= plan_.strokes.size()) {
        timer_->stop();
        emit paintingFinished();
    }
}

void PaintCanvas::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.fillRect(rect(), QColor(14, 15, 19));

    if (canvas_.isNull()) {
        p.setPen(QColor(140, 145, 160));
        p.drawText(rect(), Qt::AlignCenter,
                   QStringLiteral("Загрузите картинку и нажмите «Старт»"));
        p.end();
        return;
    }

    // вписать холст в виджет с сохранением пропорций
    const qreal availW = width() - 16;
    const qreal availH = height() - 16;
    const qreal sc = std::min(availW / canvas_.width(), availH / canvas_.height());
    const qreal dw = canvas_.width() * sc;
    const qreal dh = canvas_.height() * sc;
    const QRectF target((width() - dw) / 2.0, (height() - dh) / 2.0, dw, dh);

    p.setRenderHint(QPainter::SmoothPixmapTransform, true);
    p.setPen(QPen(QColor(52, 55, 67), 1));
    p.setBrush(Qt::NoBrush);
    p.drawRect(target.adjusted(-0.5, -0.5, 0.5, 0.5));
    p.drawImage(target, canvas_);
    p.end();
}

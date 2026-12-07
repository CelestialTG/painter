#include "PaintCanvas.h"

#include <QPainter>
#include <QPaintEvent>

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

void PaintCanvas::startPainting(double strokesPerSecond) {
    if (!plan_.valid) return;
    rate_ = std::max(10.0, strokesPerSecond);
    if (idx_ >= plan_.strokes.size()) {
        idx_ = 0;
        canvas_ = plan_.base.copy();
    }
    paused_ = false;
    acc_ = 0;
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
    acc_ += rate_ * 0.016;
    int n = int(acc_);
    acc_ -= n;

    if (n > 0) {
        QPainter p(&canvas_);
        p.setRenderHint(QPainter::Antialiasing, true);
        while (n-- > 0 && idx_ < plan_.strokes.size()) {
            drawStroke(p, plan_.strokes[idx_]);
            ++idx_;
        }
        p.end();
        update();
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

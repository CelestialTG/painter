#pragma once

#include "Pipeline.h"

#include <QWidget>
#include <QTimer>

// Рабочая зона: база (картинка) + постепенная отрисовка мазков
class PaintCanvas : public QWidget {
    Q_OBJECT
public:
    explicit PaintCanvas(QWidget* parent = nullptr);

    void setPlan(const PaintPlan& plan); // сброс и подготовка
    bool hasPlan() const { return plan_.valid; }

    void startPainting(double strokesPerSecond);
    void pausePainting();
    void resumePainting();
    void stopPainting();               // сброс к базе
    void setRate(double strokesPerSecond);
    bool isPainting() const { return timer_->isActive(); }
    bool isPaused() const { return paused_; }

    bool exportPng(const QString& path) const;
    int painted() const { return idx_; }
    int total() const { return plan_.strokes.size(); }

signals:
    void paintProgress(int painted, int total);
    void paintingFinished();

protected:
    void paintEvent(QPaintEvent* event) override;

private:
    void tick();

    PaintPlan plan_;
    QImage canvas_;
    QTimer* timer_ = nullptr;
    int idx_ = 0;
    double acc_ = 0;
    double rate_ = 900;
    bool paused_ = false;
};

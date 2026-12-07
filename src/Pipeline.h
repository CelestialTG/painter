#pragma once

#include <QThread>
#include <QImage>
#include <QColor>
#include <QVector>
#include <QString>

class QPainter;

// Все настройки рендера
struct Settings {
    int width = 1280;        // первая сторона
    int height = 720;        // вторая сторона
    int paletteSize = 12;    // сколько цветов выделить
    int quality = 1;         // 0 быстро, 1 обычно, 2 детально
    int coverage = 100;      // % площади мазками (30..200)
    int strokeSize = 100;    // % размера мазка (40..200)
    int cropMode = 0;        // 0 обрезать, 1 вписать, 2 растянуть
    bool bgFromImage = true; // фон из картинки
    QString bgHex = QStringLiteral("12121A"); // без #
    quint32 seed = 42;
    int speed = 900;         // мазков в секунду при отрисовке
};

struct Stroke {
    float x = 0, y = 0, w = 0, h = 0;
    float angle = 0;         // градусы
    QColor color;
    quint8 pass = 1;         // 0 — фоновая мозаика, 1 — детальные мазки
    quint8 shape = 0;        // вариация формы кисти для детального прохода
    qint8 paletteIndex = -1; // индекс HEX-цвета, которым окрашен мазок
};

struct PaintPlan {
    QImage base;             // холст после вписывания картинки
    QVector<QColor> palette; // палитра, отсортирована по яркости
    QVector<Stroke> strokes; // фоновые, затем детальные
    QColor bgColor;
    bool valid = false;
};

// Рисует один мазок (вызывать с включённым Antialiasing)
void drawStroke(QPainter& p, const Stroke& s);

// Вписывает картинку в холст W x H: 0 обрезать, 1 вписать, 2 растянуть
QImage fitImage(const QImage& src, int W, int H, int mode, const QColor& bg);

// "RRGGBB" без #
QString colorToHex(const QColor& c);

// Поток обдумывания: палитра (k-means) + план мазков. Длится секунды.
class Thinker : public QThread {
    Q_OBJECT
public:
    explicit Thinker(QObject* parent = nullptr);
    ~Thinker() override;
    void configure(const QImage& src, const Settings& s);
    const PaintPlan& plan() const { return plan_; }

signals:
    void progress(int percent, const QString& phase);

protected:
    void run() override;

private:
    QImage src_;
    Settings s_;
    PaintPlan plan_;
};

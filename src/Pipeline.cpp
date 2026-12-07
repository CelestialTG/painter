#include "Pipeline.h"

#include <QPainter>
#include <QtMath>

#include <algorithm>
#include <cmath>
#include <random>

using std::clamp;

namespace {

constexpr float kRadToDeg = 57.29577951308232f;

struct F3 {
    float r, g, b;
};

inline F3 pxOf(QRgb p) {
    return F3{float(qRed(p)), float(qGreen(p)), float(qBlue(p))};
}

inline float dist2(const F3& a, const F3& b) {
    const float dr = a.r - b.r, dg = a.g - b.g, db = a.b - b.b;
    return dr * dr + dg * dg + db * db;
}

inline float lumOf(const F3& c) {
    return 0.299f * c.r + 0.587f * c.g + 0.114f * c.b;
}

QColor averageColorDarkened(const QImage& img) {
    if (img.isNull()) return QColor(18, 18, 26);
    const QImage s = img.convertToFormat(QImage::Format_RGB32);
    double r = 0, g = 0, b = 0;
    long n = 0;
    const int step = std::max(1, std::min(s.width(), s.height()) / 60);
    for (int y = 0; y < s.height(); y += step) {
        const QRgb* line = reinterpret_cast<const QRgb*>(s.constScanLine(y));
        for (int x = 0; x < s.width(); x += step) {
            r += qRed(line[x]);
            g += qGreen(line[x]);
            b += qBlue(line[x]);
            ++n;
        }
    }
    if (n == 0) return QColor(18, 18, 26);
    return QColor(int(r / n * 0.45), int(g / n * 0.45), int(b / n * 0.45));
}

QVector<F3> collectSamples(const QImage& base, int stride) {
    QVector<F3> pts;
    pts.reserve((base.width() / stride + 1) * (base.height() / stride + 1));
    for (int y = 0; y < base.height(); y += stride) {
        const QRgb* line = reinterpret_cast<const QRgb*>(base.constScanLine(y));
        for (int x = 0; x < base.width(); x += stride) {
            pts.append(pxOf(line[x]));
        }
    }
    return pts;
}

// Инициализация k-means++
QVector<F3> initCentroids(const QVector<F3>& pts, int k, std::mt19937& rng) {
    QVector<F3> cent;
    cent.reserve(k);
    std::uniform_int_distribution<int> uni(0, pts.size() - 1);
    cent.append(pts[uni(rng)]);

    QVector<double> best(pts.size(), 1e18);
    for (int c = 1; c < k; ++c) {
        const F3& last = cent.last();
        double sum = 0.0;
        for (int i = 0; i < pts.size(); ++i) {
            const double d = dist2(pts[i], last);
            if (d < best[i]) best[i] = d;
            sum += best[i];
        }
        if (sum <= 0.0) {
            cent.append(pts[uni(rng)]);
            continue;
        }
        std::uniform_real_distribution<double> rd(0.0, sum);
        const double target = rd(rng);
        double acc = 0.0;
        int pick = pts.size() - 1;
        for (int i = 0; i < pts.size(); ++i) {
            acc += best[i];
            if (acc >= target) {
                pick = i;
                break;
            }
        }
        cent.append(pts[pick]);
    }
    return cent;
}

int nearestOf(const QVector<F3>& cent, const F3& p) {
    int best = 0;
    float bd = dist2(cent[0], p);
    for (int i = 1; i < cent.size(); ++i) {
        const float d = dist2(cent[i], p);
        if (d < bd) {
            bd = d;
            best = i;
        }
    }
    return best;
}

} // namespace

QString colorToHex(const QColor& c) {
    return QStringLiteral("%1%2%3")
        .arg(c.red(), 2, 16, QLatin1Char('0'))
        .arg(c.green(), 2, 16, QLatin1Char('0'))
        .arg(c.blue(), 2, 16, QLatin1Char('0'))
        .toUpper();
}

QImage fitImage(const QImage& src, int W, int H, int mode, const QColor& bg) {
    QImage out(W, H, QImage::Format_RGB32);
    out.fill(bg.isValid() ? bg : QColor(18, 18, 26));
    if (src.isNull()) return out;

    const QImage s = src.convertToFormat(QImage::Format_RGB32);
    if (mode == 2) { // растянуть
        return s.scaled(W, H, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
    }
    const double sw = s.width(), sh = s.height();
    const double sc = (mode == 0) // обрезать = заполнить
                          ? std::max(double(W) / sw, double(H) / sh)
                          : std::min(double(W) / sw, double(H) / sh); // вписать
    const int nw = std::max(1, int(std::lround(sw * sc)));
    const int nh = std::max(1, int(std::lround(sh * sc)));
    const QImage r = s.scaled(nw, nh, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
    QPainter p(&out);
    p.drawImage((W - nw) / 2, (H - nh) / 2, r);
    p.end();
    return out;
}

void drawStroke(QPainter& p, const Stroke& s) {
    p.save();
    p.translate(s.x, s.y);
    p.rotate(s.angle);
    p.setPen(Qt::NoPen);
    p.setBrush(s.color);
    const QRectF rect(-s.w / 2.0f, -s.h / 2.0f, s.w, s.h);
    if (s.pass == 0) {
        p.drawRect(rect);
    } else {
        p.drawEllipse(rect);
    }
    p.restore();
}

Thinker::Thinker(QObject* parent) : QThread(parent) {}

Thinker::~Thinker() {
    requestInterruption();
    wait(5000);
}

void Thinker::configure(const QImage& src, const Settings& s) {
    src_ = src;
    s_ = s;
    plan_ = PaintPlan{};
}

void Thinker::run() {
    plan_ = PaintPlan{};
    if (src_.isNull()) return;

    const Settings s = s_;
    const int W = s.width, H = s.height;
    std::mt19937 rng(s.seed);

    // --- Холст ---
    emit progress(2, QStringLiteral("Подготовка холста..."));
    const QColor bg = s.bgFromImage ? averageColorDarkened(src_) : QColor(QLatin1Char('#') + s.bgHex);
    plan_.bgColor = bg.isValid() ? bg : QColor(18, 18, 26);
    plan_.base = fitImage(src_, W, H, s.cropMode, plan_.bgColor);
    if (isInterruptionRequested()) return;

    // --- Яркость для направления мазков ---
    emit progress(6, QStringLiteral("Анализ яркости..."));
    QVector<quint8> lum(size_t(W) * H);
    {
        const QImage& b = plan_.base;
        for (int y = 0; y < H; ++y) {
            const QRgb* line = reinterpret_cast<const QRgb*>(b.constScanLine(y));
            quint8* out = lum.data() + size_t(y) * W;
            for (int x = 0; x < W; ++x) out[x] = quint8(qGray(line[x]));
            if ((y & 127) == 0 && isInterruptionRequested()) return;
        }
    }

    // --- Сэмплы и k-means ---
    int stride = 2, maxIter = 100, restarts = 6, maxSamples = 400000;
    if (s.quality == 0) {
        stride = 4; maxIter = 50; restarts = 3; maxSamples = 80000;
    } else if (s.quality == 2) {
        stride = 1; maxIter = 60; restarts = 4; maxSamples = 1200000;
    }
    // ограничение числа сэмплов, чтобы на больших холстах не считать бесконечно
    const int minStride = int(std::ceil(std::sqrt(double(W) * H / maxSamples)));
    stride = std::max(stride, minStride);

    const QVector<F3> pts = collectSamples(plan_.base, stride);
    if (pts.isEmpty()) return;
    emit progress(12, QStringLiteral("Сэмплов: %1").arg(pts.size()));

    double bestCost = 1e30;
    QVector<F3> bestCent;
    {
        QVector<int> assign(pts.size(), 0);
        const int k = std::max(2, std::min(s.paletteSize, int(pts.size())));
        for (int r = 0; r < restarts; ++r) {
            QVector<F3> cent = initCentroids(pts, k, rng);
            for (int it = 0; it < maxIter; ++it) {
                if (isInterruptionRequested()) return;
                // назначение
                double cost = 0.0;
                for (int i = 0; i < pts.size(); ++i) {
                    const int c = nearestOf(cent, pts[i]);
                    assign[i] = c;
                    cost += dist2(pts[i], cent[c]);
                }
                // пересчёт центроидов
                QVector<double> sr(size_t(k), 0), sg(size_t(k), 0), sb(size_t(k), 0);
                QVector<int> cnt(k, 0);
                for (int i = 0; i < pts.size(); ++i) {
                    const int c = assign[i];
                    sr[c] += pts[i].r;
                    sg[c] += pts[i].g;
                    sb[c] += pts[i].b;
                    cnt[c] += 1;
                }
                for (int c = 0; c < k; ++c) {
                    if (cnt[c] > 0) {
                        cent[c] = F3{float(sr[c] / cnt[c]), float(sg[c] / cnt[c]), float(sb[c] / cnt[c])};
                    }
                }
                if (cost < bestCost) {
                    bestCost = cost;
                    bestCent = cent;
                }
                if ((it % 5) == 4 || it == maxIter - 1) {
                    const double done = double(r * maxIter + it + 1) / double(restarts * maxIter);
                    emit progress(12 + int(46 * done), QStringLiteral("Поиск палитры..."));
                }
            }
        }
    }
    if (bestCent.isEmpty() || isInterruptionRequested()) return;

    // --- Палитра: в QColor, сортировка по яркости, снятие дублей ---
    {
        QVector<QColor> pal;
        pal.reserve(bestCent.size());
        for (const F3& c : bestCent) {
            pal.append(QColor(clamp(int(std::lround(c.r)), 0, 255),
                              clamp(int(std::lround(c.g)), 0, 255),
                              clamp(int(std::lround(c.b)), 0, 255)));
        }
        std::sort(pal.begin(), pal.end(), [](const QColor& a, const QColor& b) {
            return a.lightness() < b.lightness();
        });
        QVector<QColor> uniq;
        for (const QColor& c : pal) {
            if (!uniq.isEmpty()) {
                const QColor& p = uniq.last();
                const int dr = c.red() - p.red(), dg = c.green() - p.green(), db = c.blue() - p.blue();
                if (dr * dr + dg * dg + db * db < 28 * 28 && uniq.size() >= 2) continue;
            }
            uniq.append(c);
        }
        plan_.palette = uniq;
    }
    emit progress(60, QStringLiteral("Палитра: %1 цветов").arg(plan_.palette.size()));

    // Локальный доступ к палитре в F3
    QVector<F3> palF;
    palF.reserve(plan_.palette.size());
    for (const QColor& c : plan_.palette) palF.append(pxOf(c.rgb()));

    // --- Фоновая мозаика (крупные квадраты) ---
    emit progress(64, QStringLiteral("Разбиваю на фон..."));
    {
        const int bs = std::max(24, std::min(W, H) / 20);
        const int nblocksX = (W + bs - 1) / bs;
        std::uniform_real_distribution<float> aj(-2.5f, 2.5f);
        int row = 0;
        for (int by = 0; by < H; by += bs, ++row) {
            if (isInterruptionRequested()) return;
            for (int bi = 0; bi < nblocksX; ++bi) {
                const int bx = (row % 2 == 0) ? bi * bs : (nblocksX - 1 - bi) * bs;
                if (bx >= W) continue;
                // средний цвет блока
                double r = 0, g = 0, b = 0;
                int n = 0;
                const int stp = std::max(1, bs / 6);
                for (int yy = by; yy < std::min(by + bs, H); yy += stp) {
                    const QRgb* line = reinterpret_cast<const QRgb*>(plan_.base.constScanLine(yy));
                    for (int xx = std::max(0, bx); xx < std::min(bx + bs, W); xx += stp) {
                        r += qRed(line[xx]); g += qGreen(line[xx]); b += qBlue(line[xx]);
                        ++n;
                    }
                }
                if (n == 0) continue;
                const F3 cellC{float(r / n), float(g / n), float(b / n)};
                const F3& pc = palF[nearestOf(palF, cellC)];
                // блок = 80% палитра + 20% оригинал
                const F3 mix{0.8f * pc.r + 0.2f * cellC.r,
                             0.8f * pc.g + 0.2f * cellC.g,
                             0.8f * pc.b + 0.2f * cellC.b};
                Stroke st2;
                st2.x = float(bx + bs / 2);
                st2.y = float(by + bs / 2);
                st2.w = float(bs) * 1.06f;
                st2.h = float(bs) * 1.06f;
                st2.angle = aj(rng);
                st2.color = QColor(clamp(int(mix.r), 0, 255),
                                   clamp(int(mix.g), 0, 255),
                                   clamp(int(mix.b), 0, 255), 255);
                st2.pass = 0;
                plan_.strokes.append(st2);
            }
            if ((row & 7) == 0) {
                emit progress(64 + int(8.0 * (by + bs) / H), QStringLiteral("Разбиваю на фон..."));
            }
        }
    }

    // --- Детальные мазки ---
    emit progress(74, QStringLiteral("Планирую мазки..."));
    {
        const int cell = (s.quality == 0) ? 14 : (s.quality == 1) ? 9 : 6;
        const int cols = std::max(1, (W + cell - 1) / cell);
        const int rows = std::max(1, (H + cell - 1) / cell);
        const float sizeMul = s.strokeSize / 100.0f;

        struct Cell {
            int row, col;
        };
        QVector<Cell> cells;
        cells.reserve(rows * cols);
        for (int row = 0; row < rows; ++row) {
            // змейка: чётные ряды вперёд, нечётные назад
            for (int i = 0; i < cols; ++i) {
                const int col = (row % 2 == 0) ? i : (cols - 1 - i);
                cells.append(Cell{row, col});
            }
        }

        // отбор нужного количества (покрытие %)
        std::shuffle(cells.begin(), cells.end(), rng);
        const int want = std::max(1, int(cells.size() * s.coverage / 100.0));
        const bool extra = want > cells.size();
        QVector<Cell> chosen;
        chosen.reserve(want);
        for (int i = 0; i < want; ++i) chosen.append(cells[i % cells.size()]);
        // вернуть к порядку змейки
        std::sort(chosen.begin(), chosen.end(), [](const Cell& a, const Cell& b) {
            if (a.row != b.row) return a.row < b.row;
            return (a.row % 2 == 0) ? a.col < b.col : a.col > b.col;
        });

        std::uniform_real_distribution<float> jit(-10.0f, 10.0f);
        std::uniform_real_distribution<float> szJ(0.85f, 1.15f);
        std::uniform_real_distribution<float> hJ(0.45f, 0.68f);
        std::uniform_real_distribution<float> aJ(-7.0f, 7.0f);

        int done = 0;
        for (const Cell& c : chosen) {
            if ((done & 511) == 0 && isInterruptionRequested()) return;
            const int cx = std::min(c.col * cell + cell / 2, W - 1);
            const int cy = std::min(c.row * cell + cell / 2, H - 1);

            // средний цвет ячейки (4 точки + центр)
            double r = 0, g = 0, b = 0;
            int n = 0;
            const int off = cell / 2;
            const int xs[5] = {cx - off, cx + off, cx - off, cx + off, cx};
            const int ys[5] = {cy - off, cy - off, cy + off, cy + off, cy};
            for (int i = 0; i < 5; ++i) {
                const int xx = std::min(std::max(xs[i], 0), W - 1);
                const int yy = std::min(std::max(ys[i], 0), H - 1);
                const QRgb* line = reinterpret_cast<const QRgb*>(plan_.base.constScanLine(yy));
                r += qRed(line[xx]); g += qGreen(line[xx]); b += qBlue(line[xx]);
                ++n;
            }
            const F3 cellC{float(r / n), float(g / n), float(b / n)};
            const F3& pc = palF[nearestOf(palF, cellC)];
            // 75% палитра + 25% оригинал + дрожание — живописный набор цвета
            F3 mix{0.75f * pc.r + 0.25f * cellC.r + jit(rng),
                   0.75f * pc.g + 0.25f * cellC.g + jit(rng),
                   0.75f * pc.b + 0.25f * cellC.b + jit(rng)};

            // направление вдоль границ (перпендикуляр градиенту)
            const int d = std::max(2, cell);
            const int xm = std::max(0, cx - d), xp = std::min(W - 1, cx + d);
            const int ym = std::max(0, cy - d), yp = std::min(H - 1, cy + d);
            const int gx = int(lum[size_t(cy) * W + xp]) - int(lum[size_t(cy) * W + xm]);
            const int gy = int(lum[size_t(yp) * W + cx]) - int(lum[size_t(ym) * W + cx]);
            float ang;
            if (gx == 0 && gy == 0) {
                ang = aJ(rng) * 6.0f; // гладкая зона — лёгкий случайный разброс
            } else {
                ang = std::atan2(float(gy), float(gx)) * kRadToDeg + 90.0f + aJ(rng);
            }

            Stroke st2;
            st2.x = float(cx);
            st2.y = float(cy);
            st2.w = float(cell) * 2.0f * sizeMul * szJ(rng) * (extra ? 0.7f : 1.0f);
            st2.h = st2.w * hJ(rng);
            st2.angle = ang;
            st2.color = QColor(clamp(int(mix.r), 0, 255),
                               clamp(int(mix.g), 0, 255),
                               clamp(int(mix.b), 0, 255), 250);
            st2.pass = 1;
            plan_.strokes.append(st2);

            ++done;
            if ((done & 1023) == 0) {
                emit progress(74 + int(22.0 * done / chosen.size()), QStringLiteral("Планирую мазки..."));
            }
        }
    }

    if (isInterruptionRequested()) return;
    plan_.valid = true;
    emit progress(100, QStringLiteral("Готово: %1 мазков").arg(plan_.strokes.size()));
}

#include "Pipeline.h"

#include <QPainter>
#include <QPointF>
#include <QRectF>
#include <QElapsedTimer>
#include <QtMath>

#include <algorithm>
#include <cmath>
#include <random>

using std::clamp;

namespace {

constexpr float kRadToDeg = 57.29577951308232f;

struct RGB {
    float r, g, b;
};

// OKLab: приблизительно перцептуально-равномерное пространство цвета.
// Евклидово расстояние здесь намного лучше соответствует заметности разницы,
// чем расстояние между RGB-каналами.
struct Lab {
    float L, a, b;
};

inline RGB rgbOf(QRgb p) {
    return RGB{float(qRed(p)), float(qGreen(p)), float(qBlue(p))};
}

inline float linearize(float c) {
    c /= 255.0f;
    return c <= 0.04045f ? c / 12.92f : std::pow((c + 0.055f) / 1.055f, 2.4f);
}

inline Lab toOKLab(const RGB& rgb) {
    const float r = linearize(rgb.r), g = linearize(rgb.g), b = linearize(rgb.b);
    const float l = std::cbrt(0.4122214708f * r + 0.5363325363f * g + 0.0514459929f * b);
    const float m = std::cbrt(0.2119034982f * r + 0.6806995451f * g + 0.1073969566f * b);
    const float s = std::cbrt(0.0883024619f * r + 0.2817188376f * g + 0.6299787005f * b);
    return Lab{0.2104542553f * l + 0.7936177850f * m - 0.0040720468f * s,
               1.9779984951f * l - 2.4285922050f * m + 0.4505937099f * s,
               0.0259040371f * l + 0.7827717662f * m - 0.8086757660f * s};
}

inline float delinearize(float c) {
    c = std::clamp(c, 0.0f, 1.0f);
    return c <= 0.0031308f ? 12.92f * c : 1.055f * std::pow(c, 1.0f / 2.4f) - 0.055f;
}

inline QColor fromOKLab(const Lab& lab) {
    const auto toLinearRgb = [&lab](float chromaScale) {
        const float a = lab.a * chromaScale, b = lab.b * chromaScale;
        const float l = lab.L + 0.3963377774f * a + 0.2158037573f * b;
        const float m = lab.L - 0.1055613458f * a - 0.0638541728f * b;
        const float s = lab.L - 0.0894841775f * a - 1.2914855480f * b;
        const float l3 = l * l * l, m3 = m * m * m, s3 = s * s * s;
        return RGB{4.0767416621f * l3 - 3.3077115913f * m3 + 0.2309699292f * s3,
                   -1.2684380046f * l3 + 2.6097574011f * m3 - 0.3413193965f * s3,
                   -0.0041960863f * l3 - 0.7034186147f * m3 + 1.7076147010f * s3};
    };
    auto inGamut = [](const RGB& c) {
        return c.r >= 0 && c.r <= 1 && c.g >= 0 && c.g <= 1 && c.b >= 0 && c.b <= 1;
    };
    RGB linear = toLinearRgb(1.0f);
    if (!inGamut(linear)) {
        // Уменьшаем только chroma, сохраняя светлоту и оттенок центроида.
        float low = 0.0f, high = 1.0f;
        for (int i = 0; i < 16; ++i) {
            const float mid = (low + high) * 0.5f;
            if (inGamut(toLinearRgb(mid))) low = mid;
            else high = mid;
        }
        linear = toLinearRgb(low);
    }
    return QColor(int(std::lround(delinearize(linear.r) * 255.0f)),
                  int(std::lround(delinearize(linear.g) * 255.0f)),
                  int(std::lround(delinearize(linear.b) * 255.0f)));
}

inline float dist2(const Lab& a, const Lab& b) {
    const float dL = a.L - b.L, da = a.a - b.a, db = a.b - b.b;
    return dL * dL + da * da + db * db;
}

inline int rgbLutIndex(const RGB& rgb) {
    const int r = std::clamp(int(std::lround(rgb.r)), 0, 255) >> 3;
    const int g = std::clamp(int(std::lround(rgb.g)), 0, 255) >> 3;
    const int b = std::clamp(int(std::lround(rgb.b)), 0, 255) >> 3;
    return (r * 32 + g) * 32 + b;
}

QColor averageColorDarkened(const QImage& img) {
    if (img.isNull()) return QColor(18, 18, 26);
    double r = 0, g = 0, b = 0, weight = 0;
    const int stepX = std::max(1, int(std::ceil(img.width() / 100.0)));
    const int stepY = std::max(1, int(std::ceil(img.height() / 100.0)));
    for (int y = 0; y < img.height(); y += stepY) {
        for (int x = 0; x < img.width(); x += stepX) {
            const QRgb px = img.pixel(x, y);
            const double a = qAlpha(px) / 255.0;
            r += qRed(px) * a;
            g += qGreen(px) * a;
            b += qBlue(px) * a;
            weight += a;
        }
    }
    if (weight <= 0.0) return QColor(18, 18, 26);
    return QColor(int(r / weight * 0.45), int(g / weight * 0.45), int(b / weight * 0.45));
}

QVector<Lab> collectSamples(const QImage& base, int stride, const Thinker& thinker) {
    QVector<Lab> pts;
    pts.reserve((base.width() / stride + 1) * (base.height() / stride + 1));
    for (int y = 0; y < base.height(); y += stride) {
        if (thinker.isInterruptionRequested()) return {};
        const QRgb* line = reinterpret_cast<const QRgb*>(base.constScanLine(y));
        for (int x = 0; x < base.width(); x += stride) {
            pts.append(toOKLab(rgbOf(line[x])));
        }
    }
    return pts;
}

// Инициализация k-means++
QVector<Lab> initCentroids(const QVector<Lab>& pts, int k, std::mt19937& rng,
                           const Thinker& thinker) {
    QVector<Lab> cent;
    cent.reserve(k);
    std::uniform_int_distribution<int> uni(0, pts.size() - 1);
    cent.append(pts[uni(rng)]);

    QVector<double> best(pts.size(), 1e18);
    for (int c = 1; c < k; ++c) {
        if (thinker.isInterruptionRequested()) return {};
        const Lab& last = cent.last();
        double sum = 0.0;
        for (int i = 0; i < pts.size(); ++i) {
            if ((i & 4095) == 0 && thinker.isInterruptionRequested()) return {};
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

int nearestOf(const QVector<Lab>& cent, const Lab& p) {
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
    if (W <= 0 || H <= 0) return {};
    QImage out(W, H, QImage::Format_RGB32);
    out.fill(bg.isValid() ? bg : QColor(18, 18, 26));
    if (src.isNull()) return out;

    const double sw = src.width(), sh = src.height();
    QRectF sourceRect(0, 0, sw, sh);
    QRectF targetRect;
    if (mode == 0) { // обрезать = заполнить, не создавая огромную промежуточную картинку
        const double sourceAspect = sw / sh;
        const double targetAspect = double(W) / H;
        if (sourceAspect > targetAspect) {
            const double cropW = sh * targetAspect;
            sourceRect.setX((sw - cropW) / 2.0);
            sourceRect.setWidth(cropW);
        } else {
            const double cropH = sw / targetAspect;
            sourceRect.setY((sh - cropH) / 2.0);
            sourceRect.setHeight(cropH);
        }
        targetRect = QRectF(0, 0, W, H);
    } else if (mode == 2) { // растянуть
        targetRect = QRectF(0, 0, W, H);
    } else { // вписать с сохранением пропорций
        const double scale = std::min(double(W) / sw, double(H) / sh);
        const double dw = sw * scale;
        const double dh = sh * scale;
        targetRect = QRectF((W - dw) / 2.0, (H - dh) / 2.0, dw, dh);
    }

    QPainter p(&out);
    p.setRenderHint(QPainter::SmoothPixmapTransform, true);
    p.drawImage(targetRect, src, sourceRect);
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
    } else if (s.shape == 0) {
        p.drawEllipse(rect);
    } else if (s.shape == 1) {
        // Заострённые концы и широкая середина выглядят как короткий мазок кистью.
        const QPointF points[] = {
            QPointF(-s.w * 0.50f, 0),
            QPointF(-s.w * 0.28f, -s.h * 0.44f),
            QPointF(s.w * 0.25f, -s.h * 0.50f),
            QPointF(s.w * 0.50f, 0),
            QPointF(s.w * 0.20f, s.h * 0.46f),
            QPointF(-s.w * 0.32f, s.h * 0.38f),
        };
        p.drawConvexPolygon(points, int(sizeof(points) / sizeof(points[0])));
    } else {
        // Плоский рубленый мазок — полезен для угловатых игровых силуэтов.
        const QPointF points[] = {
            QPointF(-s.w * 0.50f, -s.h * 0.18f),
            QPointF(-s.w * 0.36f, -s.h * 0.50f),
            QPointF(s.w * 0.36f, -s.h * 0.42f),
            QPointF(s.w * 0.50f, -s.h * 0.12f),
            QPointF(s.w * 0.44f, s.h * 0.28f),
            QPointF(s.w * 0.18f, s.h * 0.50f),
            QPointF(-s.w * 0.42f, s.h * 0.38f),
        };
        p.drawConvexPolygon(points, int(sizeof(points) / sizeof(points[0])));
    }
    p.restore();
}

Thinker::Thinker(QObject* parent) : QThread(parent) {}

Thinker::~Thinker() {
    requestInterruption();
    // QThread must not be destroyed while run() is still executing.
    wait();
}

void Thinker::configure(const QImage& src, const Settings& s) {
    src_ = src;
    s_ = s;
    plan_ = PaintPlan{};
}

void Thinker::run() {
    plan_ = PaintPlan{};
    if (src_.isNull()) return;

    Settings s = s_;
    s.width = clamp(s.width, 1, 4096);
    s.height = clamp(s.height, 1, 4096);
    s.paletteSize = clamp(s.paletteSize, 2, 24);
    s.quality = clamp(s.quality, 0, 2);
    s.coverage = clamp(s.coverage, 30, 200);
    s.strokeSize = clamp(s.strokeSize, 40, 200);
    s.cropMode = clamp(s.cropMode, 0, 2);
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
    int stride = 2, maxIter = 28, restarts = 3, maxSamples = 100000;
    if (s.quality == 0) {
        stride = 4; maxIter = 16; restarts = 2; maxSamples = 40000;
    } else if (s.quality == 2) {
        stride = 1; maxIter = 36; restarts = 3; maxSamples = 180000;
    }
    // K-means имеет стоимость O(samples × цветов × итераций × запусков).
    // Ограничение выборки удерживает задержки в разумных пределах даже для 4K.
    const int minStride = int(std::ceil(std::sqrt(double(W) * H / maxSamples)));
    stride = std::max(stride, minStride);

    const QVector<Lab> pts = collectSamples(plan_.base, stride, *this);
    if (pts.isEmpty() || isInterruptionRequested()) return;
    emit progress(12, QStringLiteral("Сэмплов: %1").arg(pts.size()));

    // Целевое время «думания»: k-means крутится (минимум restarts запусков),
    // пока не набрано targetMs. Так обдумывание всегда занимает секунды,
    // независимо от скорости машины и ранней сходимости.
    const qint64 targetMs = (s.quality == 0) ? 500 : (s.quality == 1) ? 2400 : 4500;
    QElapsedTimer thinkClock;
    thinkClock.start();

    double bestCost = 1e30;
    QVector<Lab> bestCent;
    {
        const int k = std::max(2, std::min(s.paletteSize, int(pts.size())));
        QVector<int> assign(pts.size(), -1);
        for (int r = 0; r < restarts || (thinkClock.elapsed() < targetMs && r < 5000); ++r) {
            QVector<Lab> cent = initCentroids(pts, k, rng, *this);
            if (cent.size() != k || isInterruptionRequested()) return;
            std::fill(assign.begin(), assign.end(), -1);
            for (int it = 0; it < maxIter; ++it) {
                if (isInterruptionRequested()) return;
                bool changed = false;
                for (int i = 0; i < pts.size(); ++i) {
                    if ((i & 4095) == 0 && isInterruptionRequested()) return;
                    const int c = nearestOf(cent, pts[i]);
                    changed |= assign[i] != c;
                    assign[i] = c;
                }

                QVector<double> sL(size_t(k), 0), sa(size_t(k), 0), sb(size_t(k), 0);
                QVector<int> cnt(k, 0);
                for (int i = 0; i < pts.size(); ++i) {
                    if ((i & 4095) == 0 && isInterruptionRequested()) return;
                    const int c = assign[i];
                    sL[c] += pts[i].L;
                    sa[c] += pts[i].a;
                    sb[c] += pts[i].b;
                    ++cnt[c];
                }
                for (int c = 0; c < k; ++c) {
                    if (cnt[c] > 0) {
                        cent[c] = Lab{float(sL[c] / cnt[c]), float(sa[c] / cnt[c]), float(sb[c] / cnt[c])};
                    }
                }

                // Сравниваем именно обновлённые центроиды, а не предыдущие —
                // иначе сохранённая стоимость не соответствует лучшей палитре.
                double cost = 0.0;
                for (int i = 0; i < pts.size(); ++i) {
                    if ((i & 4095) == 0 && isInterruptionRequested()) return;
                    cost += dist2(pts[i], cent[assign[i]]);
                }
                if (cost < bestCost) {
                    bestCost = cost;
                    bestCent = cent;
                }
                if ((it % 4) == 3 || it == maxIter - 1 || !changed) {
                    const double frac =
                        std::min(1.0, double(thinkClock.elapsed()) / double(targetMs));
                    emit progress(12 + int(46 * frac), QStringLiteral("Поиск палитры..."));
                }
                if (!changed) break;
            }
            emit progress(12 + int(46 * std::min(1.0, double(thinkClock.elapsed()) / double(targetMs))),
                         QStringLiteral("Поиск палитры..."));
        }
    }
    if (bestCent.isEmpty() || isInterruptionRequested()) return;

    // --- Палитра: центроиды OKLab обратно в sRGB, затем сортировка и дедупликация ---
    {
        QVector<QColor> pal;
        pal.reserve(bestCent.size());
        for (const Lab& c : bestCent) pal.append(fromOKLab(c));
        std::sort(pal.begin(), pal.end(), [](const QColor& a, const QColor& b) {
            const Lab la = toOKLab(rgbOf(a.rgb()));
            const Lab lb = toOKLab(rgbOf(b.rgb()));
            if (la.L != lb.L) return la.L < lb.L;
            if (la.a != lb.a) return la.a < lb.a;
            return la.b < lb.b;
        });
        QVector<QColor> uniq;
        QVector<Lab> uniqLab;
        for (const QColor& c : pal) {
            const Lab lab = toOKLab(rgbOf(c.rgb()));
            bool duplicate = false;
            for (const Lab& accepted : uniqLab) {
                if (dist2(lab, accepted) < 0.0004f) { // ΔE_OK < 0.02
                    duplicate = true;
                    break;
                }
            }
            if (!duplicate) {
                uniq.append(c);
                uniqLab.append(lab);
            }
        }
        plan_.palette = uniq;
    }
    emit progress(60, QStringLiteral("Палитра: %1 цветов").arg(plan_.palette.size()));

    // Палитра в OKLab нужна, чтобы назначать близкие по восприятию цвета.
    QVector<Lab> palLab;
    palLab.reserve(plan_.palette.size());
    for (const QColor& c : plan_.palette) palLab.append(toOKLab(rgbOf(c.rgb())));

    // LUT 32³: сложные OKLab-преобразования выполняются один раз на цветовой
    // корзине, а не повторяются для каждого из сотен тысяч мазков.
    constexpr int kColorLutSize = 32 * 32 * 32;
    QVector<QRgb> blockColorLut(kColorLutSize);
    QVector<QRgb> detailColorLut(kColorLutSize);
    QVector<quint8> paletteIndexLut(kColorLutSize);
    for (int ri = 0; ri < 32; ++ri) {
        for (int gi = 0; gi < 32; ++gi) {
            for (int bi = 0; bi < 32; ++bi) {
                const int index = (ri * 32 + gi) * 32 + bi;
                const RGB sample{float(ri * 8 + 4), float(gi * 8 + 4), float(bi * 8 + 4)};
                const Lab cellLab = toOKLab(sample);
                const int paletteIndex = nearestOf(palLab, cellLab);
                const Lab& pc = palLab[paletteIndex];
                paletteIndexLut[index] = quint8(paletteIndex);
                const QColor block = fromOKLab(Lab{0.8f * pc.L + 0.2f * cellLab.L,
                                                    0.8f * pc.a + 0.2f * cellLab.a,
                                                    0.8f * pc.b + 0.2f * cellLab.b});
                const QColor detail = fromOKLab(Lab{0.75f * pc.L + 0.25f * cellLab.L,
                                                     0.75f * pc.a + 0.25f * cellLab.a,
                                                     0.75f * pc.b + 0.25f * cellLab.b});
                blockColorLut[index] = qRgb(block.red(), block.green(), block.blue());
                detailColorLut[index] = qRgb(detail.red(), detail.green(), detail.blue());
            }
        }
    }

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
                const RGB cellC{float(r / n), float(g / n), float(b / n)};
                const QRgb mix = blockColorLut[rgbLutIndex(cellC)];
                Stroke st2;
                st2.x = float(bx + bs / 2);
                st2.y = float(by + bs / 2);
                st2.w = float(bs) * 1.06f;
                st2.h = float(bs) * 1.06f;
                st2.angle = aj(rng);
                st2.color = QColor(qRed(mix), qGreen(mix), qBlue(mix), 255);
                st2.pass = 0;
                st2.paletteIndex = qint8(paletteIndexLut[rgbLutIndex(cellC)]);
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
            double priority = 0.0;
        };
        QVector<Cell> cells;
        cells.reserve(rows * cols);
        for (int row = 0; row < rows; ++row) {
            // змейка: чётные ряды вперёд, нечётные назад
            for (int i = 0; i < cols; ++i) {
                const int col = (row % 2 == 0) ? i : (cols - 1 - i);
                cells.append(Cell{row, col, 0.0});
            }
        }

        const int want = std::max(1, int(cells.size() * s.coverage / 100.0));
        const bool extra = want > cells.size();
        QVector<Cell> chosen;
        chosen.reserve(want);
        if (want < cells.size()) {
            // При редком покрытии чаще оставляем мазки на контурах и контрастных
            // деталях, но случайная составляющая сохраняет живое разнообразие.
            std::uniform_real_distribution<double> unit(1.0e-6, 1.0);
            for (Cell& c : cells) {
                const int cx = std::min(c.col * cell + cell / 2, W - 1);
                const int cy = std::min(c.row * cell + cell / 2, H - 1);
                const int d = std::max(2, cell);
                const int gx = int(lum[size_t(cy) * W + std::min(W - 1, cx + d)]) -
                               int(lum[size_t(cy) * W + std::max(0, cx - d)]);
                const int gy = int(lum[size_t(std::min(H - 1, cy + d)) * W + cx]) -
                               int(lum[size_t(std::max(0, cy - d)) * W + cx]);
                const double edge = std::sqrt(double(gx) * gx + double(gy) * gy);
                const double weight = 0.8 + 1.8 * std::min(1.0, edge / 96.0);
                c.priority = -std::log(unit(rng)) / weight;
            }
            std::partial_sort(cells.begin(), cells.begin() + want, cells.end(),
                              [](const Cell& a, const Cell& b) { return a.priority < b.priority; });
            for (int i = 0; i < want; ++i) chosen.append(cells[i]);
        } else {
            std::shuffle(cells.begin(), cells.end(), rng);
            for (int i = 0; i < want; ++i) chosen.append(cells[i % cells.size()]);
        }
        // вернуть к порядку змейки
        std::sort(chosen.begin(), chosen.end(), [](const Cell& a, const Cell& b) {
            if (a.row != b.row) return a.row < b.row;
            return (a.row % 2 == 0) ? a.col < b.col : a.col > b.col;
        });

        std::uniform_int_distribution<int> colorDither(-2, 2);
        std::uniform_real_distribution<float> szJ(0.85f, 1.15f);
        std::uniform_real_distribution<float> hJ(0.45f, 0.68f);
        std::uniform_real_distribution<float> aJ(-7.0f, 7.0f);
        std::uniform_real_distribution<float> flatAngle(-90.0f, 90.0f);
        std::uniform_int_distribution<int> brushShape(0, 2);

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
            const RGB cellC{float(r / n), float(g / n), float(b / n)};
            const QRgb baseColor = detailColorLut[rgbLutIndex(cellC)];
            const QColor strokeColor(
                std::clamp(qRed(baseColor) + colorDither(rng), 0, 255),
                std::clamp(qGreen(baseColor) + colorDither(rng), 0, 255),
                std::clamp(qBlue(baseColor) + colorDither(rng), 0, 255));

            // Структурный тензор усредняет направление границы вокруг ячейки,
            // поэтому мазки лучше следуют контурам, а не реагируют на шум одного пикселя.
            const int d = std::max(2, cell);
            const int radius = std::max(1, cell / 2);
            const int ox[5] = {0, -radius, radius, 0, 0};
            const int oy[5] = {0, 0, 0, -radius, radius};
            double jxx = 0, jyy = 0, jxy = 0;
            for (int q = 0; q < 5; ++q) {
                const int px = std::min(std::max(cx + ox[q], 0), W - 1);
                const int py = std::min(std::max(cy + oy[q], 0), H - 1);
                const int gx = int(lum[size_t(py) * W + std::min(W - 1, px + d)]) -
                               int(lum[size_t(py) * W + std::max(0, px - d)]);
                const int gy = int(lum[size_t(std::min(H - 1, py + d)) * W + px]) -
                               int(lum[size_t(std::max(0, py - d)) * W + px]);
                jxx += double(gx) * gx;
                jyy += double(gy) * gy;
                jxy += double(gx) * gy;
            }
            const double trace = jxx + jyy;
            const float coherence = trace > 0.0
                ? float(std::sqrt((jxx - jyy) * (jxx - jyy) + 4.0 * jxy * jxy) / trace)
                : 0.0f;
            const float edgeStrength = float(std::min(1.0, std::sqrt(trace / 5.0) / 80.0));
            const float ang = coherence < 0.12f
                ? flatAngle(rng)
                : 0.5f * std::atan2(float(2.0 * jxy), float(jxx - jyy)) * kRadToDeg +
                      90.0f + aJ(rng);

            Stroke st2;
            st2.x = float(cx);
            st2.y = float(cy);
            // Крупнее в спокойных областях, мельче у резких контуров.
            st2.w = float(cell) * 2.0f * sizeMul * szJ(rng) *
                    (1.15f - 0.45f * edgeStrength) * (extra ? 0.7f : 1.0f);
            st2.h = st2.w * hJ(rng) * (1.15f - 0.35f * coherence);
            st2.angle = ang;
            st2.color = QColor(strokeColor.red(), strokeColor.green(), strokeColor.blue(), 250);
            st2.pass = 1;
            st2.shape = quint8(brushShape(rng));
            st2.paletteIndex = qint8(paletteIndexLut[rgbLutIndex(cellC)]);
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

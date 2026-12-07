#pragma once

#include "Pipeline.h"

#include <QMainWindow>
#include <QElapsedTimer>

class QLabel;
class QPushButton;
class QSpinBox;
class QComboBox;
class QCheckBox;
class QLineEdit;
class QProgressBar;
class QSlider;
class QTimer;
class QVBoxLayout;
class PaintCanvas;
class Thinker;
class QCloseEvent;
class QDragEnterEvent;
class QDropEvent;

class MainWindow : public QMainWindow {
    Q_OBJECT
public:
    explicit MainWindow(QWidget* parent = nullptr);

protected:
    void closeEvent(QCloseEvent* e) override;
    void dragEnterEvent(QDragEnterEvent* e) override;
    void dropEvent(QDropEvent* e) override;

private:
    void openImage();
    void loadImage(const QString& path);
    void startRender();
    void togglePause();
    void stopRender();
    void exportPng();
    void copyAllHex();
    void randomizeSeed();
    void calibrateRust();
    void startRustDrawing();
    void rustDrawingTick();
    QVector<Stroke> buildRustRasterStrokes() const;
    void stopRustDrawing(bool completed = false);
    void exportRustPlan();
    void editPaletteHex(int index, QLineEdit* edit);
    void savePreset();
    void deletePreset();
    void loadPreset(const QString& name);
    void refreshPresets(const QString& select = QString());
    bool seedDefaultPresets();

    void onThinkerProgress(int pct, const QString& phase);
    void onThinkerFinished();
    void onPaintProgress(int painted, int total);
    void onPaintingFinished();
    void buildPaletteRows(const QVector<QColor>& palette);
    void setUiState(bool thinking, bool painting);

    Settings readSettings() const;
    void applySettings(const Settings& s);
    QString presetsDir() const;

    QImage source_;
    Thinker* thinker_ = nullptr;
    PaintCanvas* canvas_ = nullptr;
    QElapsedTimer thinkTimer_;
    QElapsedTimer paintTimer_;
    qint64 thinkMs_ = 0;
    bool thinking_ = false;
    bool ignoreNextThinkerFinished_ = false;

    // виджеты панели
    QLabel* preview_ = nullptr;
    QLabel* screenRegionLbl_ = nullptr;
    QCheckBox* rustFillBoard_ = nullptr;
    QCheckBox* rustPixelBrush_ = nullptr;
    QVector<Stroke> rustRasterStrokes_;
    int screenRegionX_ = 0;
    int screenRegionY_ = 0;
    int screenRegionW_ = 0;
    int screenRegionH_ = 0;
    int hexFieldX_ = 0;
    int hexFieldY_ = 0;
    QSpinBox* widthSpin_ = nullptr;
    QSpinBox* heightSpin_ = nullptr;
    QComboBox* crop_ = nullptr;
    QSpinBox* palSpin_ = nullptr;
    QComboBox* qual_ = nullptr;
    QSlider* covSlider_ = nullptr;
    QLabel* covLbl_ = nullptr;
    QSlider* szSlider_ = nullptr;
    QLabel* szLbl_ = nullptr;
    QCheckBox* chkBg_ = nullptr;
    QLineEdit* bgEdit_ = nullptr;
    QSpinBox* seedSpin_ = nullptr;
    QSlider* speedSlider_ = nullptr;
    QLabel* speedLbl_ = nullptr;
    QPushButton* startBtn_ = nullptr;
    QPushButton* pauseBtn_ = nullptr;
    QPushButton* stopBtn_ = nullptr;
    QPushButton* exportBtn_ = nullptr;
    QPushButton* exportRustPlanBtn_ = nullptr;
    QPushButton* rustRunBtn_ = nullptr;
    QProgressBar* progress_ = nullptr;
    QTimer* rustTimer_ = nullptr;
    QElapsedTimer rustClock_;
    qint64 rustWaitMs_ = 0;
    int rustStrokeIndex_ = 0;
    QVector<int> rustStrokeOrder_;
    int rustCurrentPalette_ = -1;
    quintptr rustOwnerWindow_ = 0;
    quintptr rustTargetWindow_ = 0;
    bool rustWaitingForFocus_ = false;
    bool rustDrawingActive_ = false;
    bool rustCalibrated_ = false;
    QLabel* phaseLbl_ = nullptr;
    QComboBox* presetCombo_ = nullptr;
    QVBoxLayout* paletteLayout_ = nullptr;
    QVector<QLineEdit*> paletteEdits_;
    QVector<QLabel*> paletteSwatches_;
};

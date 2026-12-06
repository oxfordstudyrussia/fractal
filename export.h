#pragma once
#include "project.h"
#include <QRect>

struct ExportOptions {
    QString path;
    QSize size;
    bool jpeg=false;
    int quality=95; // JPEG 1..100
    int samples=1; // 1..4 samples per axis
    int limit=512; // 1..4096 for iterative formulas
    int patternDetail=1; // minimum geometric detail size factor 1, 2, 4
};
constexpr QRgb exportMatte=0xff080c17;
constexpr int maxExportSide=16384;
constexpr int maxExportPixels=100000000;
QRect exportRect(QSize source,QSize target);
QString exportError(QSize source,const ExportOptions& options); // does not validate path
struct ExportResult {
    QString error;
    bool cancelled=false;
    int bands=0;
    qint64 invalid=0; // mathematically undefined samples
};
// range = tone mapping of the original full image. Each band uses the same scale.
ExportResult exportImage(Gpu&,const Scene&,ColorRange range,const ExportOptions&,
                         std::function<bool()> cancel={},std::function<void(int)> progress={});

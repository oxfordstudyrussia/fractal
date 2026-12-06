#pragma once

#include "core.h"
#include <QImage>
#include <array>

class QWidget;

inline constexpr int paletteCount=8, stopCount=9;
using Stops = std::array<QRgb,stopCount>;
struct Colors {
    int palette=0;
    int phase=0, repeats=1, saturation=100; // phase and saturation in percent
    bool reverse=false;
    Stops edits{}; // opaque RGB or zero to use the named preset at this stop
    bool operator==(const Colors&) const = default;
};
struct PaletteState {
    Colors colors;
    std::array<Stops,paletteCount> edits{};
    bool operator==(const PaletteState&) const = default;
};
struct ColorRange {
    float low=0.f, span=8.f;
};

QRgb colorStop(const Colors&, int index);
QRgb ramp(const Colors&, double phase);
ColorRange rangeOf(const Frame&);
QImage colorize(const Frame&, int w, int h, const Colors&, bool carpet, const ColorRange* range=nullptr);
QImage colorize(const Frame&, int w, int h, int palette);
QWidget* palettePanel(std::function<void(Colors)> callback);
// The active gradient is mirrored in edits[colors.palette].
PaletteState paletteState(QWidget* panel);
void showPalette(QWidget* panel,const PaletteState& state); // updates widgets without a callback

#pragma once
#include "core.h"
#include <bit>

class QWidget;

inline std::string patternError(Pattern pattern) {
    int n=pattern.side;
    if(n!=3 && n!=5) return "Допустимые сетки — 3 × 3 и 5 × 5.";
    if(pattern.holes >> (n*n)) return "Ячейка выходит за пределы сетки.";
    if(!pattern.holes) return "Оставьте хотя бы одну тёмную ячейку.";
    if(std::popcount(pattern.holes)>n*n-2) return "Оставьте хотя бы две светлые ячейки.";
    return {};
}

QWidget* patternPanel(std::function<void(Pattern)> changed);
void showPattern(QWidget* panel, Pattern pattern);

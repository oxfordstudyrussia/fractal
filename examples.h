#pragma once
#include "core.h"
#include <array>
#include <algorithm>

inline const std::array<Formula,5> formulas{{
    {}, {"Жюлиа","c","z^2+k"}, {"Горящий корабль","0","fold(z)^2+c"},
    {"Трикорн","0","conj(z)^2+c"}, {"Мультиброт","0","z^3+c"}
}};

inline int simpleGpuFormula(const Formula& f) {
    auto strip=[](const std::string& s) {
        std::string t=s;std::erase_if(t,[](char ch){return ch==' '||ch=='\t';});return t;
    };
    auto step=strip(f.step),initial=strip(f.initial);
    if(strip(f.stop)!="abs(z)>16")return 0;
    for(size_t i=1;i<formulas.size();++i)
        if(initial==formulas[i].initial && step==formulas[i].step)return int(i);
    return 0;
}

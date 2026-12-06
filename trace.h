#pragma once
#include "core.h"

struct TraceStep { std::string re,im,magnitude; };
enum class TraceEnd { Limit, Stop, Invalid };
struct Trace {
    // Decimal coordinates of c. Feeding them back into tracePoint recovers
    // the same internal MPFR value even when the pixel spacing is recurring.
    std::string re,im;
    // Entry n holds z_n. The stopping step is included. An undefined
    // initial value, update or predicate ends the trace before that entry.
    std::vector<TraceStep> points;
    TraceEnd end=TraceEnd::Limit;
    int bits=0;
};
Trace tracePixel(const View& v,int w,int h,int x,int y);
Trace tracePoint(const View& v,const std::string& re,const std::string& im);

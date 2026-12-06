#include "color.h"
#include <cmath>
#include <algorithm>

// Nine equally spaced colours in a ring, including a smooth last-to-first transition.
static constexpr QRgb stops[paletteCount][stopCount] = {
    {0x070923,0x171750,0x383c96,0x4778cb,0x50cae7,0xb8faf4,0xffebba,0xfc9659,0x902e60},
    {0x120926,0x381854,0x803968,0xd7575b,0xff9951,0xffd58a,0xfff5d9,0xcf86a1,0x633d84},
    {0x06142b,0x152d52,0x1e6275,0x169b9e,0x36ddbb,0xb1ffda,0xf8f9ce,0x9693fc,0x5645a0},
    {0x100824,0x361157,0x7f2d9f,0xc544c4,0xfe70b2,0xffc3c7,0xfff3e4,0x82dcec,0x5254a8},
    {0x031c24,0x073838,0x075f50,0x279570,0x93c46a,0xdfec9b,0xfff3ce,0xd9954b,0x632a34},
    {0x10101a,0x351423,0x6d1427,0xbd2832,0xfc5737,0xffa12c,0xffe47c,0xfff9dc,0x795570},
    {0x171141,0x8d2cb0,0xf73978,0xff9736,0xffed68,0x83ed78,0x1cd8b7,0x1ba1ef,0x4c4be8},
    {0x070707,0x171717,0x363636,0x5f5f5f,0x999999,0xd5d5d5,0xffffff,0xaaaaaa,0x424242}
};

QRgb colorStop(const Colors& c, int index) {
    return c.edits[index] ? c.edits[index] : (stops[c.palette][index] | 0xff000000u);
}

QRgb ramp(const Colors& c, double phase) {
    double u=phase*(c.reverse?-c.repeats:c.repeats)+(c.phase%100)*.01;
    u=(u-std::floor(u))*stopCount;
    int i=std::min(int(u),stopCount-1);
    QRgb a=colorStop(c,i), b=colorStop(c,(i+1)%stopCount);
    double t=u-i;
    double r=qRed(a)+t*(qRed(b)-qRed(a));
    double g=qGreen(a)+t*(qGreen(b)-qGreen(a));
    double bb=qBlue(a)+t*(qBlue(b)-qBlue(a));
    double y=.2126*r+.7152*g+.0722*bb;
    auto channel=[&](double v){return std::clamp(int(y+(v-y)*(.01*c.saturation)+.5),0,255);};
    return qRgb(channel(r),channel(g),channel(bb));
}

// Pass the same ColorRange to consecutive preview frames so the color of
// any particular point is independent of preview resolution and movement.
ColorRange rangeOf(const Frame& frame) {
    std::vector<float> values;
    size_t step=std::clamp(frame.pixels.size()/8192,size_t(1),size_t(67));
    values.reserve(frame.pixels.size()/step+1);
    for (size_t i=0; i<frame.pixels.size(); i+=step) {
        auto p=frame.pixels[i];
        if (p.iter && p.iter!=UINT32_MAX && std::isfinite(p.smooth)) values.push_back(p.smooth);
    }
    if (values.empty()) return {};
    float low=*std::min_element(values.begin(),values.end());
    auto high=values.begin()+values.size()*9/10;
    std::nth_element(values.begin(),high,values.end());
    return {low,std::max(2.f,*high-low)};
}

namespace {
constexpr int n=16384;
struct Table {
    Colors colors;
    bool carpet=false, ready=false;
    std::array<QRgb,2*n+1> lut;
    void prepare(const Colors& c,bool geometric) {
        if (ready && colors==c && carpet==geometric) return;
        colors=c;
        carpet=geometric;
        ready=true;
        if (geometric) {
            for(int i=0;i<=n;++i) lut[i]=ramp(c,double(i)/n);
            return;
        }
        // Denser sampling near the beginning of the escape-time range.
        // Negative entries are used if zooming out with a frozen range.
        for(int i=0;i<n;++i) {
            double phase=.70*std::log1p(2.*i/(n-i))/std::log(3.);
            lut[n+i]=ramp(c,.04+phase);
            lut[n-i]=ramp(c,.04-phase);
        }
        lut.front()=lut[1];
        lut.back()=lut[2*n-1];
    }
};
}

QImage colorize(const Frame& frame,int w,int h,const Colors& c,bool carpet,const ColorRange* range) {
    QImage image(w,h,QImage::Format_RGB32);
    auto out=reinterpret_cast<QRgb*>(image.bits());
    if (!out) throw std::bad_alloc();
    thread_local Table table;
    table.prepare(c,carpet);
    const auto& lut=table.lut;
    ColorRange bounds=carpet?ColorRange{}:(range?*range:rangeOf(frame));
    const QRgb interior=(c.palette==7||!c.saturation)?0xff070707:0xff040618;
    for (auto p:frame.pixels) {
        if (p.iter==UINT32_MAX || !std::isfinite(p.smooth)) *out++=0xffff00ff;
        else if (!p.iter) *out++=interior;
        else if (carpet) *out++=lut[std::clamp(int(n*p.smooth+.5f),0,n)];
        else {
            float d=p.smooth-bounds.low;
            *out++=lut[n+int(n*d/(std::abs(d)+bounds.span))];
        }
    }
    return image;
}

QImage colorize(const Frame& frame,int w,int h,int palette) {
    return colorize(frame,w,h,Colors{palette},false);
}

#pragma once
#include <string>
#include <vector>
#include <memory>
#include <cstdint>
#include <functional>

// Camera spans width units horizontally. Pixel centres have positive imaginary part upwards.
struct Formula {
    std::string name="Мандельброт", initial="0", step="z^2+c", stop="abs(z)>16";
    double a=-0.8, b=0.156; // k = a + b*i
    bool operator==(const Formula&) const = default;
};
struct Pattern {
    int side=3;
    uint32_t holes=1u<<4; // row-major, 1 = removed
    bool operator==(const Pattern&) const = default;
};
struct View {
    std::string re, im, width;
    int limit;
    bool carpet=false;
    Formula formula;
    Pattern pattern;
    bool operator==(const View&) const = default;
};
View preset(int index); // 0 overview, 1 medium, 2 deep
View carpetHome();
// cx/cy are offsets from centre, both normalized by viewport width (cy positive upwards).
View zoom(View v, double cx, double cy, double factor); // new width = old width / factor
View pan(View v, double cx, double cy); // add offsets * width
struct Point { double re, im; };
Point offsetOf(const View& v,const View& origin); // (v.center-origin.center) / origin.width
double widthRatio(const View& v,const View& origin);
View zoomUnits(View v,double cx,double cy,int units,unsigned base=2); // base^(units/240)
View between(const View& start,const View& to,double fraction);
struct Pixel { uint32_t iter; float smooth; }; // iter = 0 for non-escape, UINT32_MAX for invalid
std::vector<Point> orbit(const View& v);
std::vector<Point> orbitResiduals(const View& v);
Pixel sample(const View& v, int w, int h, int x, int y, double yFactor=1.0);

struct Frame { std::vector<Pixel> pixels; double gpuMs; int refined=0; }; // row-major, top-left origin
class Gpu {
    struct Impl;
    std::unique_ptr<Impl> impl;
public:
    explicit Gpu(const std::vector<uint32_t>& spirv);
    ~Gpu();
    std::string name() const;
    // Empty reference selects direct FP64. Empty pixels if cancelled.
    Frame render(const View& v,int w,int h,const std::vector<Point>& reference,
                 const std::function<bool()>& cancel = {});
    // w × h is the full sample grid. Only [firstRow, firstRow+rows) is
    // allocated and returned, with unchanged sample centres and detail.
    // yFactor compensates for rounding the fitted output size to whole pixels.
    // patternScale >= 1 controls the minimum visible hole size in samples.
    Frame renderBand(const View& v,int w,int h,int firstRow,int rows,
                     const std::vector<Point>& reference,const std::function<bool()>& cancel = {},
                     double yFactor=1.0,float patternScale=1.f);
};

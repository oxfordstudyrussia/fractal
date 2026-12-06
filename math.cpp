#include "core.h"

#include <mpfr.h>
#include <cmath>
#include <stdexcept>

namespace {
constexpr auto rnd = MPFR_RNDN;
constexpr int bits = 768;
constexpr int checkBits = 1024;

template<int Precision> struct Real {
    mpfr_t value;
    Real() {
        mpfr_init2(value, Precision);
        mpfr_set_zero(value, 1);
    }
    explicit Real(const std::string& s) : Real() {
        if (mpfr_set_str(value, s.c_str(), 10, rnd) != 0 || !mpfr_number_p(value))
            throw std::invalid_argument("Invalid decimal coordinate");
    }
    ~Real() { mpfr_clear(value); }
    Real(const Real&) = delete;
    Real& operator=(const Real&) = delete;
    operator mpfr_ptr() { return value; }
    double asDouble() const { return mpfr_get_d(value, rnd); }
};
using Number = Real<bits>;
using Check = Real<checkBits>;

// Store 222 significant decimal digits, leaving ~9 guard digits in MPFR.
// Build locale-independent strings even on systems with decimal commas.
std::string decimal(const Number& n) {
    if (mpfr_zero_p(n.value)) return "0";
    mpfr_exp_t e;
    char buf[226];
    mpfr_get_str(buf, &e, 10, 222, n.value, rnd);
    bool negative = buf[0] == '-';
    std::string s(buf + (negative ? 1 : 0));
    while (s.back() == '0') s.pop_back();
    if (e < -5 || e > 16) {
        if (s.size() > 1) s.insert(1, ".");
        s += "e" + std::to_string(e - 1);
    } else if (e <= 0) {
        s = "0." + std::string(-e, '0') + s;
    } else if (std::size_t(e) >= s.size()) {
        s.append(e - s.size(), '0');
    } else {
        s.insert(e, ".");
    }
    return negative ? "-" + s : s;
}

void moveCentre(View& v, Number& distance, double cx, double cy) {
    auto add = [&](std::string& coordinate, double amount) {
        if (!std::isfinite(amount)) throw std::invalid_argument("Invalid offset");
        if (amount == 0) return;
        Number base(coordinate), offset;
        mpfr_mul_d(offset, distance, amount, rnd);
        mpfr_add(base, base, offset, rnd);
        coordinate = decimal(base);
    };
    add(v.re, cx);
    add(v.im, cy);
}
}

View preset(int index) {
    switch (index) {
    case 0: return {"-0.65", "0", "5", 512};
    case 1: return {"-0.745", "0.11308", "0.0005", 1024};
    case 2:
        // Approximated Misiurewicz parameter: solve z5^2 + z5 + c = 0
        // by Newton iteration, with z0 = 0 and z(n+1) = z(n)^2 + c.
        // Then z6 = -z5 and z7 = z6. The fixed point is repelling.
        return {"-0.562202621523037212744969596262961926232336058758686314223392436"
                "936778763529409395876339819352721917561027565277321604994412188651"
                "7456821612667234075533702178583480841038249412",
                "0.6428171490727752488996246566278309414729973977359324832188637522"
                "187414186665305250506208297596058253499621851820475176924383444492"
                "909668557904807708436177122548579849260520104",
                "5e-24", 1536};
    default: throw std::invalid_argument("Unknown preset");
    }
}

View zoom(View v, double cx, double cy, double factor) {
    if (!(factor > 0) || !std::isfinite(factor))
        throw std::invalid_argument("Invalid zoom factor");
    if (factor == 1) return v;
    Number oldWidth(v.width), newWidth, delta;
    mpfr_div_d(newWidth, oldWidth, factor, rnd);
    mpfr_sub(delta, oldWidth, newWidth, rnd);
    moveCentre(v, delta, cx, cy);
    v.width = decimal(newWidth);
    return v;
}

View pan(View v, double cx, double cy) {
    Number width(v.width);
    moveCentre(v, width, cx, cy);
    return v;
}

Point offsetOf(const View& v,const View& origin) {
    Number width(origin.width);
    auto axis = [&](const std::string& a,const std::string& b) {
        if(a==b) return 0.0;
        Number x(a), y(b);
        mpfr_sub(x,x,y,rnd);
        mpfr_div(x,x,width,rnd);
        return x.asDouble();
    };
    return {axis(v.re,origin.re),axis(v.im,origin.im)};
}

double widthRatio(const View& v,const View& origin) {
    Number a(v.width), b(origin.width);
    mpfr_div(a,a,b,rnd);
    return a.asDouble();
}

// Fractional wheel steps and their inverses must agree even hundreds of
// steps away from the original view. Never round the target scale to double.
View zoomUnits(View v,double cx,double cy,int units,unsigned base) {
    Number factor, old(v.width), width, delta;
    mpfr_set_si(factor,units,rnd);
    mpfr_div_ui(factor,factor,240,rnd);
    mpfr_ui_pow(factor,base,factor,rnd);
    mpfr_div(width,old,factor,rnd);
    mpfr_sub(delta,old,width,rnd);
    moveCentre(v,delta,cx,cy);
    v.width=decimal(width);
    return v;
}

// Interpolate width exponentially and the centre linearly in *width*.
// This keeps the focus point stationary, including at extreme magnifications.
View between(const View& a,const View& b,double f) {
    if(f<=0)return a;
    if(f>=1)return b;
    double logRatio=std::log(widthRatio(b,a));
    if(std::abs(logRatio)>30)return b;
    double t=std::abs(logRatio)<1e-12? f : std::expm1(f*logRatio)/std::expm1(logRatio);
    auto mix=[&](const std::string& first,const std::string& last) {
        if(first==last)return last;
        Number x(first), y(last);
        mpfr_sub(y,y,x,rnd);
        mpfr_mul_d(y,y,t,rnd);
        mpfr_add(x,x,y,rnd);
        return decimal(x);
    };
    return {mix(a.re,b.re),mix(a.im,b.im),mix(a.width,b.width),b.limit,b.carpet,b.formula,b.pattern};
}

static std::vector<Point> trajectory(const View& v,bool residuals) {
    Number cr(v.re), ci(v.im), re, im, re2, im2, norm;
    std::vector<Point> path;
    path.reserve(v.limit + 1);
    path.push_back({0, 0});
    for (int i = 0; i < v.limit; ++i) {
        mpfr_mul(im, re, im, rnd);
        mpfr_mul_2ui(im, im, 1, rnd);
        mpfr_add(im, im, ci, rnd);
        mpfr_sub(re, re2, im2, rnd);
        mpfr_add(re, re, cr, rnd);
        auto part = [&](Number& z) {
            double hi=z.asDouble();
            if (!residuals) return hi;
            mpfr_sub_d(norm,z,hi,rnd);
            return norm.asDouble();
        };
        path.push_back({part(re), part(im)});
        mpfr_sqr(re2, re, rnd);
        mpfr_sqr(im2, im, rnd);
        mpfr_add(norm, re2, im2, rnd);
        if (mpfr_cmp_ui(norm.value, 256) > 0) break;
    }
    return path;
}
std::vector<Point> orbit(const View& v) { return trajectory(v,false); }
std::vector<Point> orbitResiduals(const View& v) { return trajectory(v,true); }

// Independent reference test: evaluate the recurrence from zero directly
// at the exact sample position. No GPU offset rounding, rebasing, analytic
// interior shortcuts or reference-orbit data participate in this test.
Pixel sample(const View& v, int w, int h, int x, int y,double yFactor) {
    Check a(v.re), b(v.im), width(v.width), t;
    auto shift = [&](Check& p, long twiceOffset) {
        mpfr_mul_si(t, width, twiceOffset, rnd);
        mpfr_div_ui(t, t, 2UL * w, rnd);
        mpfr_add(p, p, t, rnd);
    };
    shift(a, 2L*x + 1 - w);
    if(yFactor!=1.)mpfr_mul_d(width,width,yFactor,rnd);
    shift(b, h - 1 - 2L*y);
    Check u, vIm, u2, v2, total;
    for (int n = 1; n <= v.limit; ++n) {
        mpfr_sub(t, u2, v2, rnd);
        mpfr_mul_2ui(u, u, 1, rnd);
        mpfr_fma(vIm, u, vIm, b, rnd);
        mpfr_add(u, t, a, rnd);
        mpfr_sqr(u2, u, rnd);
        mpfr_sqr(v2, vIm, rnd);
        mpfr_add(total, u2, v2, rnd);
        if (mpfr_cmp_ui(total.value, 256) > 0) {
            double smooth = n + 1 - std::log2(0.5 * std::log2(total.asDouble()));
            return {static_cast<uint32_t>(n), static_cast<float>(smooth)};
        }
    }
    return {0, 0};
}

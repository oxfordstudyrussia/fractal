#include "trace.h"
#include "examples.h"
#include "formula.h"
#include <QDir>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <mpfr.h>
#include <cmath>
#include <stdexcept>

namespace {
constexpr auto roundMode=MPFR_RNDN;
constexpr int referenceBits=2048;
void require(bool ok,const std::string& message) {
    if(!ok)throw std::runtime_error(message);
}
struct Big {
    mpfr_t x;
    Big(){mpfr_init2(x,referenceBits);mpfr_set_zero(x,1);}
    ~Big(){mpfr_clear(x);}
    Big(const Big&)=delete;
    Big& operator=(const Big&)=delete;
    explicit Big(const std::string& s):Big() {
        require(mpfr_set_str(x,s.c_str(),10,roundMode)==0 && mpfr_number_p(x),
                "Not a finite decimal");
    }
    operator mpfr_ptr(){return x;}
};
double error(const std::string& actual,Big& expected) {
    Big d(actual);
    mpfr_sub(d,d,expected,MPFR_RNDA);
    return std::abs(mpfr_get_d(d,MPFR_RNDA));
}

// Work from physical edges and a pixel pitch, independently of tracePixel.
// Rows are measured upwards from the lower border.
void location(Big& centre, Big& pitch, int count, int fromEdge) {
    Big half,offset;
    mpfr_mul_d(half,pitch,count*0.5,roundMode);
    mpfr_sub(centre,centre,half,roundMode);
    mpfr_mul_d(offset,pitch,fromEdge+0.5,roundMode);
    mpfr_add(centre,centre,offset,roundMode);
}
struct Stats {
    int traces=0,values=0,stops=0;
    double coordinate=0,component=0,magnitude=0;
};
// Independent recurrence in real components. No production expression
// compiler, orbit() or interpolation routines participate in the reference.
uint32_t compare(const View& v,int rule,int w,int h,int col,int row,Stats& stats) {
    auto trace=tracePixel(v,w,h,col,row);
    require(trace.bits==768,"Unexpected trace precision");
    Big a(v.re),b(v.im),pitch(v.width);
    mpfr_div_ui(pitch,pitch,w,roundMode);
    location(a,pitch,w,col);
    location(b,pitch,h,h-1-row);
    stats.coordinate=std::max({stats.coordinate,error(trace.re,a),error(trace.im,b)});
    Big x,y,xx,yy,u,t,r,oneTenth("0.1");
    if(rule==1 || rule==5) {
        mpfr_set(x,a,roundMode);
        mpfr_set(y,b,roundMode);
    }
    if(rule==1) {
        // Exact decimal input of the built-in Julia parameter.
        mpfr_set_str(a,"-0.8",10,roundMode);
        mpfr_set_str(b,"0.156",10,roundMode);
    }
    uint32_t stop=0;
    for(int n=0;n<=v.limit;++n) {
        mpfr_sqr(xx,x,roundMode);
        mpfr_sqr(yy,y,roundMode);
        mpfr_add(r,xx,yy,roundMode);
        mpfr_sqrt(r,r,roundMode);
        require(trace.points.size()>size_t(n),"Trace too short");
        const auto& p=trace.points[n];
        ++stats.values;
        stats.component=std::max({stats.component,error(p.re,x),error(p.im,y)});
        stats.magnitude=std::max(stats.magnitude,error(p.magnitude,r));
        // For z(n)=z(n-1)/2, the distance to the previous point is |z(n)|.
        if(n && (rule==5 ? mpfr_cmp(r.x,oneTenth.x)<0 : mpfr_cmp_ui(r.x,16)>0)) {
            stop=n;
            break;
        }
        if(n==v.limit)break;
        if(rule==5) {
            mpfr_div_2ui(x,x,1,roundMode);
            mpfr_div_2ui(y,y,1,roundMode);
        } else if(rule==4) {
            // z^3 = x(x^2-3y^2) + iy(3x^2-y^2).
            mpfr_mul_ui(t,yy,3,roundMode);
            mpfr_sub(t,xx,t,roundMode);
            mpfr_fma(x,x,t,a,roundMode);
            mpfr_mul_ui(t,xx,3,roundMode);
            mpfr_sub(t,t,yy,roundMode);
            mpfr_fma(y,y,t,b,roundMode);
        } else {
            mpfr_mul(u,x,y,roundMode);
            if(rule==2)mpfr_abs(u.x,u.x,roundMode);
            if(rule==3)mpfr_neg(u,u,roundMode);
            mpfr_mul_ui(u,u,2,roundMode);
            mpfr_add(y,u,b,roundMode);
            mpfr_sub(xx,xx,yy,roundMode);
            mpfr_add(x,xx,a,roundMode);
        }
    }
    require(trace.end==(stop?TraceEnd::Stop:TraceEnd::Limit) &&
            trace.points.size()==size_t((stop?stop:v.limit)+1),"Stop or length differs");
    ++stats.traces;
    if(stop)++stats.stops;
    return stop;
}

void grid(Gpu& gpu,QJsonArray& runs,View v,int rule,int w,int h,bool deep=false) {
    bool cpu=rule==5;
    v.formula=cpu ? Formula{"Сжатие","c","z/2","abs(z-zprev)<0.1"} : formulas.at(rule);
    auto frame=cpu ? formulaRender(v,w,h) :
        gpu.render(v,w,h,deep?orbit(v):std::vector<Point>{});
    Stats stats;
    for(int y=0;y<h;++y)for(int x=0;x<w;++x) {
        try {
            auto n=compare(v,rule,w,h,x,y,stats);
            require(frame.pixels.at(y*w+x).iter==n,"Renderer stop differs");
            require(stats.coordinate<1e-210 &&
                    std::max(stats.component,stats.magnitude)<1e-140,
                    "Reference error exceeds tolerance");
        } catch(const std::exception& e) {
            throw std::runtime_error(v.formula.name+" width "+v.width+" ("+
                std::to_string(x)+","+std::to_string(y)+") "+e.what());
        }
    }
    runs.append(QJsonObject{
        {"formula",QString::fromStdString(v.formula.name)},
        {"width",QString::fromStdString(v.width)},{"limit",v.limit},
        {"grid",QJsonArray{w,h}},{"pixels",stats.traces},
        {"orbit_values_including_z0",stats.values},{"met_condition",stats.stops},
        {"renderer",cpu?"CPU":"Vulkan"},{"renderer_stop_mismatches",0},
        {"max_abs_coordinate_error",stats.coordinate},
        {"max_abs_component_error",stats.component},
        {"max_abs_magnitude_error",stats.magnitude}
    });
}

void known() {
    View v=preset(0);
    v.limit=5;
    auto realOrbit=[&](const char* c,TraceEnd end,std::initializer_list<long> sequence){
        auto trace=tracePoint(v,c,"0");
        require(trace.end==end && trace.points.size()==sequence.size(),"Known orbit length or end");
        int n=0;
        for(long re:sequence) {
            auto& p=trace.points[n++];
            Big x(p.re),y(p.im),r(p.magnitude);
            require(mpfr_cmp_si(x.x,re)==0 && mpfr_zero_p(y.x) &&
                    mpfr_cmp_si(r.x,std::abs(re))==0,"Known orbit value");
        }
    };
    realOrbit("0", TraceEnd::Limit,{0,0,0,0,0,0});
    realOrbit("-1",TraceEnd::Limit,{0,-1,0,-1,0,-1});
    realOrbit("1", TraceEnd::Stop,{0,1,2,5,26});
    realOrbit("16",TraceEnd::Stop,{0,16,272}); // strict > threshold
    v.formula.stop="abs(z)>=16";
    realOrbit("16",TraceEnd::Stop,{0,16});
    v.formula={"n","c","z+n","re(z-zprev)>=5"};
    realOrbit("2",TraceEnd::Stop,{2,3,5,8,12,17}); // stop on last allowed step
    v.formula={"division","1/c","z","n>2"};
    realOrbit("0",TraceEnd::Invalid,{});
    v.formula={"division","0","1/(z-1)+2","n>2"};
    realOrbit("0",TraceEnd::Invalid,{0,1});
    v.formula={"division","0","z","1/n>1/re(z)"};
    realOrbit("0",TraceEnd::Invalid,{0});
    v=preset(2);v.width="5e-60";
    auto pixel=tracePixel(v,1440,960,720,480);
    auto other=tracePixel(v,1440,960,721,480);
    require(pixel.re!=other.re && pixel.points[1].re!=other.points[1].re,"Deep pixels merged");
    auto replay=tracePoint(v,pixel.re,pixel.im);
    require(replay.end==pixel.end && replay.points.size()==pixel.points.size(),"Replay length");
    for(size_t n=0;n<replay.points.size();++n)
        require(replay.points[n].re==pixel.points[n].re && replay.points[n].im==pixel.points[n].im &&
                replay.points[n].magnitude==pixel.points[n].magnitude,"Replay value");
}
}

int traceCheck(Gpu& gpu) {
    QJsonObject report{{"reference_bits",referenceBits},{"trace_bits",768},
                       {"gpu",QString::fromStdString(gpu.name())}};
    QJsonArray runs;
    bool passed=false;
    try {
        known();
        report["known_and_invalid_orbits_passed"]=true;
        report["deep_pixel_replay_passed"]=true;
        for(int rule=0;rule<6;++rule)grid(gpu,runs,{"-0.375","-0.125","4",32},rule,8,6);
        View deep=preset(2);
        grid(gpu,runs,deep,0,7,4,true);
        deep.width="5e-60";
        grid(gpu,runs,deep,0,7,4,true);
        int count=0,points=0;
        double worst=0;
        for(const QJsonValue row:runs) {
            count+=row["pixels"].toInt();
            points+=row["orbit_values_including_z0"].toInt();
            worst=std::max({worst,row["max_abs_component_error"].toDouble(),
                            row["max_abs_magnitude_error"].toDouble()});
        }
        report["tested_pixels"]=count;
        report["orbit_values_including_z0"]=points;
        report["max_abs_error_re_im_or_magnitude"]=worst;
        report["renderer_stop_mismatches"]=0;
        passed=true;
    } catch(const std::exception& e) {report["error"]=QString::fromUtf8(e.what());}
    report["passed"]=passed;
    report["runs"]=runs;
    QDir dir("results/stage5");
    if(!dir.mkpath("."))return 2;
    QSaveFile file(dir.filePath("accuracy.json"));
    auto data=QJsonDocument(report).toJson();
    if(!file.open(QIODevice::WriteOnly)||file.write(data)!=data.size()||!file.commit())return 2;
    return passed?0:1;
}

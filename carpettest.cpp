#include "core.h"
#include "pattern.h"
#include <algorithm>
#include <cmath>
#include <fstream>
#include <iostream>
#include <stdexcept>

namespace {
constexpr int w=256, h=256;
Frame render(Gpu& gpu, View view) {
    auto frame=gpu.render(view,w,h,{});
    if(frame.pixels.size()!=w*h) throw std::runtime_error("Missing frame");
    for(auto px : frame.pixels)
        if(px.iter==UINT32_MAX || !std::isfinite(px.smooth) ||
            (view.carpet && (!px.iter || px.smooth<0 || px.smooth>1)))
            throw std::runtime_error("Invalid pixel");
    return frame;
}
void compare(const char* name, const Frame& a, const Frame& b) {
    float diff=0, low=1, high=0;
    for(size_t i=0; i<a.pixels.size(); ++i) {
        low=std::min(low,a.pixels[i].smooth);
        high=std::max(high,a.pixels[i].smooth);
        diff=std::max(diff,std::abs(a.pixels[i].smooth-b.pixels[i].smooth));
    }
    std::cout<<name<<" max phase difference "<<diff<<" range "<<low<<".."<<high<<"\n";
    if(diff>0.001f || high-low<0.2f) throw std::runtime_error(name);
}

void checkMasks(Gpu& gpu) {
    if(patternError({3,0}).empty() || patternError({5,1u<<25}).empty() ||
       patternError({3,0x1fe}).empty() || patternError({4,1}).empty())
        throw std::runtime_error("Invalid mask accepted");
    int tested=0;
    // Exercise all 3x3 anchors, including configurations with removed corners.
    for(int n:{3,5})for(uint32_t m=1;m<512;++m) {
        Pattern p{n,n==3 ? m : ((2654435761u*m) & ((1u<<25)-1))};
        if(!patternError(p).empty())continue;
        auto a=carpetHome();
        a.pattern=p;
        auto b=zoomUnits(a,0,0,240,n);
        auto original=gpu.render(a,46,35,{}), enlarged=gpu.render(b,46,35,{});
        float low=1,high=0;
        for(size_t i=0;i<original.pixels.size();++i) {
            float x=original.pixels[i].smooth,y=enlarged.pixels.at(i).smooth;
            if(!(x>=0&&x<=1&&std::abs(x-y)<.001f))
                throw std::runtime_error("Scaling failed for mask "+std::to_string(p.holes));
            low=std::min(x,low);high=std::max(x,high);
        }
        if(high-low<.05f)throw std::runtime_error("Empty pattern");
        ++tested;
    }
    std::cout<<tested<<" masks passed origin scale tests\n";
    auto a=carpetHome();
    a.pattern={5,0x8a8a};
    for(const char* width: {"5e-1000","5e1000"}) {
        a.width=width;
        compare("factor five",render(gpu,a),render(gpu,zoomUnits(a,0,0,240,5)));
    }
    a.re=".34";a.im="-.16";a.width="1.25";
    auto b=a;b.re="1.7";b.im="-.8";b.width="6.25";
    compare("factor five off centre",render(gpu,a),render(gpu,b));
    a.re="1";a.im="1";a.width="5e-120";a.pattern={5,1u<<12};
    b=a;b.re="5";b.im="5";b.width="25e-120";
    compare("factor five deep off centre",render(gpu,a),render(gpu,b));
}
}

int main(int argc,char** argv) {
    try {
        std::ifstream f(argc>1?argv[1]:"Orbita/studio5.spv",std::ios::binary | std::ios::ate);
        if(!f || f.tellg()<=0 || f.tellg()%4) throw std::runtime_error("Invalid shader file");
        std::vector<uint32_t> code(f.tellg()/4);
        if(!f.seekg(0).read(reinterpret_cast<char*>(code.data()),code.size()*4))
            throw std::runtime_error("Cannot read shader");
        Gpu gpu(code);
        std::cout<<gpu.name()<<"   "<<w<<" x "<<h<<"\n";
        checkMasks(gpu);
        for(const char* width: {"5","5e-60","5e60","5e-1000","5e1000"}) {
            View v=carpetHome();
            v.width=width;
            auto triple=zoomUnits(v,0,0,240,3);
            if(std::abs(widthRatio(between(v,triple,.5),v)-1/std::sqrt(3.))>1e-12)
                throw std::runtime_error("Interpolation at extreme scale");
            compare(width,render(gpu,v),render(gpu,triple));
        }
        compare("off centre",render(gpu,{"-0.14","0.62","0.87",512,true}),
                             render(gpu,{"-0.42","1.86","2.61",512,true}));
        // An arbitrarily large hole meets the origin of the local grid.
        // Here both worlds have numerically identical obstacles in view.
        View corner={"1","1","5e-60",512,true};
        const auto frame=render(gpu,corner);
        corner.re=corner.im="1797010299914431210413179829509605039731475627537851106401"; // 3^120
        compare("large offset",frame,render(gpu,corner));
        if(frame.pixels[w/8*w+7*w/8].smooth>0.15f)
            throw std::runtime_error("Missing hole at positive corner");
        compare("level transition",render(gpu,{"1","1","0.499999999",512,true}),
                                   render(gpu,{"1","1","0.500000001",512,true}));
        auto far=preset(0);
        far.width="5e60";
        render(gpu,far);
        std::cout<<"Mandelbrot wide view finite. All tests passed.\n";
    } catch(const std::exception& e) {
        std::cerr<<e.what()<<"\n";
        return 1;
    }
}

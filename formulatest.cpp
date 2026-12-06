#include "formula.h"
#include <chrono>
#include <cmath>
#include <complex>
#include <iostream>
#include <stdexcept>

static void check(bool ok,const char* message) {
    if(!ok)throw std::runtime_error(message);
}

static void validation() {
    Formula f;
    check(mandelbrot(f)&&formulaError(f).empty(),"built-in routing");
    f.step=" z ^ 2 + c ";
    check(mandelbrot(f)&&formulaError(f).empty(),"whitespace");
    for(const char* bad:{"", "z^13", "z^0.5", "z^-1", "zprev", "sqrt(z)", "2i",
                          "re(z", "z^2; exit()", "1e9999", "z++", "()", "2,5", "1+\n*"}) {
        f.step=bad;
        check(!formulaError(f).empty(),"bad expression accepted");
    }
    f.step=std::string(33,'(')+"z"+std::string(33,')');
    check(!formulaError(f).empty(),"unbounded nesting");
    f.step=std::string(512,' ')+"z";
    check(!formulaError(f).empty(),"unbounded length");
    f.step="z";
    for(int i=0;i<129;++i)f.step+="+z";
    check(!formulaError(f).empty(),"operator limit");
    f.step="z^2+c";
    for(const char* bad:{"z>2","abs(z)","re(z) > k","abs(z)>2 || n>3","n=1"}) {
        f.stop=bad;
        check(!formulaError(f).empty(),"bad comparison accepted");
    }
    f.stop="n>=2";f.initial="z";
    check(!formulaError(f).empty(),"unbound z");
}

static void arithmetic() {
    View v{"0.5","-0.25","1",32};
    v.formula.a=-.25;v.formula.b=.125;
    for(const char* width:{"1","1e-24"}) {
        v.width=width;
        auto test=[&](const char* init,const char* step,const char* stop,uint32_t n){
            v.formula.initial=init;v.formula.step=step;v.formula.stop=stop;
            check(formulaError(v.formula).empty(),step);
            check(formulaRender(v,1,1).pixels.at(0).iter==n,step);
        };
        test("-2^2","z+2*3","re(z)>=8",2);
        test("c","z/2","abs(z-zprev)<0.1",3);
        test("a+b*i","z+k","im(z)>=.5",3);
        test("0","z+fold(k)","re(z)>=1",4);
        test("0","z+conj(k)","im(z)<=-0.5",4);
        test("c","z/c","re(z)>=1",1);
        test("0","z+i^10","re(z)<-2",3);
        test("i","z^7","n>=5",5);
        test("0","z+n","re(z)>5",3);
        test("0","z+1","abs(z)>=2",2);
        test("0","z+1","abs(z)>2",3);
        test("0","1/(z-z)","n>0",UINT32_MAX);
        test("k","z^0","n>100",0);
    }
}

static void compare() {
    // Independent direct calculation. Dyadic centres, dimensions and
    // parameter make inputs identical in both paths.
    constexpr int w=64,h=48;
    View v{"-0.5","0","4",96};
    const char* labels[]={"z^2+c","z^2+k","fold(z)^2+c","conj(z)^2+c"};
    for(int s=0;s<4;++s) {
        v.formula.step=labels[s];v.formula.initial=s==1?"c":"0";
        v.formula.a=-.75;v.formula.b=.125;
        Frame f=formulaRender(v,w,h);
        for(int y=0;y<h;++y)for(int x=0;x<w;++x) {
            using C=std::complex<double>;
            C c(-.5+4.*(x+.5-w*.5)/w,4.*(h*.5-y-.5)/w),z;
            if(s==1){z=c;c={-.75,.125};}
            uint32_t expected=0;
            for(int n=1;n<=v.limit;++n){
                if(s==2)z={std::abs(z.real()),std::abs(z.imag())};
                if(s==3)z=std::conj(z);
                z=z*z+c;
                if(std::norm(z)>256){expected=n;break;}
            }
            check(f.pixels.at(y*w+x).iter==expected,labels[s]);
        }
    }
    std::cout<<"Four quadratic rules: 12288/12288 escape counts match.\n";
}

static void precision() {
    View v{"1","0","6e-60",32};
    v.formula.initial="(c-1)*1e60";v.formula.step="z+1";v.formula.stop="re(z)>0.5";
    check(formulaDeep(v),"MPFR routing");
    auto f=formulaRender(v,3,1);
    check(f.pixels.at(0).iter==3 && f.pixels.at(1).iter==1 && f.pixels.at(2).iter==1,
          "deep neighbour precision");
    v.formula.initial="1.000000000000000000000000000001";
    v.formula.step="(z-1)*1e30";
    check(formulaRender(v,1,1).pixels[0].iter==1,"literal precision");
    v.formula.initial="0";v.formula.step="z^2+c";v.formula.stop="n>5000";
    v.re="0";v.limit=4096;
    int polls=0;
    auto start=std::chrono::steady_clock::now();
    check(formulaRender(v,256,128,[&]{return ++polls>=3;}).pixels.empty(),"cancellation");
    auto elapsed=std::chrono::duration<double>(std::chrono::steady_clock::now()-start);
    check(elapsed.count()<2,"slow cancellation");
    std::cout<<"Deep coordinates and literals passed. Cancellation test: "<<elapsed.count()<<" s.\n";
}

int main() {
    try {
        validation();arithmetic();compare();precision();
        std::cout<<"Formula checks passed.\n";return 0;
    } catch(const std::exception& e){std::cerr<<e.what()<<"\n";return 1;}
}

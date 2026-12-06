#include "core.h"
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <thread>

int main(int argc, char** argv) {
    constexpr int w=1920, h=1080, workers=6;
    std::ifstream spv(argc>1 ? argv[1] : "Orbita/studio5.spv",std::ios::binary | std::ios::ate);
    if (!spv || spv.tellg()<=0 || spv.tellg()%4) return 1;
    std::vector<uint32_t> code(spv.tellg()/4);
    if (!spv.seekg(0).read(reinterpret_cast<char*>(code.data()),code.size()*4)) return 1;
    Gpu gpu(code);
    const View v=preset(2);
    auto frame=gpu.render(v,w,h,orbit(v));
    if (frame.pixels.size()!=w*h) return 2;
    // Optional regression mode: shader path on the command line, x y pairs on stdin.
    if (argc>1) {
        int x,y,fail=0,n=0;
        while(std::cin>>x>>y) {
            if(x<0||x>=w||y<0||y>=h)return 3;
            ++n;
            fail += frame.pixels[y*w+x].iter != sample(v,w,h,x,y).iter;
        }
        std::cout << fail << "/" << n << " mismatches\n";
        return n && !fail ? 0 : 5;
    }
    std::vector<Pixel> cpu(w*h);
    auto start=std::chrono::steady_clock::now();
    {
        std::array<std::jthread,workers> jobs;
        for (int t=0;t<workers;++t) jobs[t]=std::jthread([&,t] {
            for (int y=t;y<h;y+=workers) {
                for (int x=0;x<w;++x) cpu[y*w+x]=sample(v,w,h,x,y);
                if (t==0 && y%108==0) std::cerr << y << "/" << h << "\n";
            }
        });
    }
    double seconds=std::chrono::duration<double>(std::chrono::steady_clock::now()-start).count();
    std::ofstream out("results/deep-check.json");
    out << std::setprecision(16)
        << "{\n\"device\":" << std::quoted(gpu.name())
        << ",\n\"center\":[" << std::quoted(v.re) << "," << std::quoted(v.im) << "]"
        << ",\n\"width\":" << std::quoted(v.width)
        << ",\n\"limit\":" << v.limit
        << ",\n\"resolution\":[" << w << "," << h << "]"
        << ",\n\"cpu_reference_bits\":1024,\n\"cpu_workers\":" << workers
        << ",\n\"cpu_seconds\":" << seconds
        << ",\n\"pixels\":" << cpu.size()
        << ",\n\"iter_or_invalid_mismatches_x_y_gpu_cpu\":[";
    int iter=0,status=0,invalid=0,both=0,smooth=0,worst=0;
    double sum=0,maxError=0;
    for (int i=0;i<w*h;++i) {
        const Pixel a=frame.pixels[i], b=cpu[i];
        if (b.iter>unsigned(v.limit) || !std::isfinite(b.smooth)) return 3;
        bool bad=a.iter>unsigned(v.limit) || !std::isfinite(a.smooth);
        if (bad || a.iter!=b.iter) {
            if (iter++) out << ",";
            out << "[" << i%w << "," << i/w << "," << a.iter << "," << b.iter << "]";
        }
        if (bad) {++invalid; continue;}
        if (bool(a.iter)!=bool(b.iter)) ++status;
        if (a.iter && b.iter) {
            ++both;
            double error=std::abs(double(a.smooth)-b.smooth);
            sum+=error;
            smooth+=error!=0;
            if (error>maxError) { maxError=error; worst=i; }
        }
    }
    out << "],\n\"gpu_invalid\":" << invalid
        << ",\n\"iter_mismatches_including_invalid\":" << iter
        << ",\n\"escape_status_mismatches_excluding_invalid\":" << status
        << ",\n\"both_escaped\":" << both
        << ",\n\"smooth_differences\":" << smooth
        << ",\n\"smooth_mean_abs_error\":" << sum/std::max(1,both)
        << ",\n\"smooth_max_abs_error\":" << maxError
        << ",\n\"smooth_worst_xy\":[" << worst%w << "," << worst/w << "]\n}\n";
    out.close();
    return out ? 0 : 4;
}

#include "export.h"
#include "formula.h"
#include "examples.h"
#include <QBuffer>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QImageWriter>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>
#include <cmath>
#include <stdexcept>

namespace {
void require(bool ok,const QString& what) {
    if(!ok)throw std::runtime_error(what.toStdString());
}
struct Diff {
    int changed=0,maxChannel=0;
    double meanChannel=0;
};
Diff difference(QImage a,QImage b) {
    require(!a.isNull()&&a.size()==b.size(),"Invalid decoded image or dimensions");
    a=a.convertToFormat(QImage::Format_RGB32);b=b.convertToFormat(QImage::Format_RGB32);
    Diff d;
    for(int y=0;y<a.height();++y) {
        const auto p=reinterpret_cast<const QRgb*>(a.constScanLine(y));
        const auto q=reinterpret_cast<const QRgb*>(b.constScanLine(y));
        for(int x=0;x<a.width();++x)if(p[x]!=q[x]) {
            ++d.changed;
            for(int shift:{0,8,16}) {
                int delta=std::abs(int((p[x]>>shift)&255)-int((q[x]>>shift)&255));
                d.maxChannel=std::max(d.maxChannel,delta);
                d.meanChannel+=delta;
            }
        }
    }
    d.meanChannel/=3.*a.width()*a.height();
    return d;
}
QImage referenceJPEG(const QImage& image,int quality) {
    QByteArray data;
    QBuffer buffer(&data);buffer.open(QIODevice::WriteOnly);
    QImageWriter writer(&buffer,"jpeg");writer.setQuality(quality);
    require(writer.write(image),"Reference JPEG encoding failed");
    return QImage::fromData(data,"JPEG");
}
// Independent slow reference for a linear-light box filter.
QImage average(QImage in,int count) {
    QImage out(in.width()/count,in.height()/count,QImage::Format_RGB32);
    double linear[256];
    for(int i=0;i<256;i++) {
        double t=i/255.;
        linear[i]=t<=.04045?t/12.92:std::pow((t+.055)/1.055,2.4);
    }
    for(int y=0;y<out.height();++y)for(int x=0;x<out.width();++x) {
        QRgb rgb=0xff000000;
        for(int channel:{0,8,16}) {
            double sum=0;
            for(int j=0;j<count;j++)for(int i=0;i<count;i++)
                sum+=linear[(in.pixel(x*count+i,y*count+j)>>channel)&255];
            double t=sum/(count*count);
            double s=t<=.0031308?12.92*t:1.055*std::pow(t,1./2.4)-.055;
            rgb|=QRgb(std::lround(s*255))<<channel;
        }
        out.setPixel(x,y,rgb);
    }
    return out;
}
}

int exportTests(Gpu& gpu) {
    QDir dir("results/stage4");
    if(!QDir().mkpath(dir.path()))return 1;
    QJsonObject report{{"gpu",QString::fromStdString(gpu.name())},{"passed",false}};
    QJsonArray images;
    try {
        QTemporaryDir tmp(dir.filePath("checks-XXXXXX"));
        require(tmp.isValid(),"Cannot create scratch folder");
        auto run=[&](const Scene& s,ColorRange range,const ExportOptions& o) {
            auto result=exportImage(gpu,s,range,o);
            require(!result.cancelled&&result.error.isEmpty(),"Export failed: "+result.error);
            require(!result.invalid,"Unexpected undefined samples");
            return result.bands;
        };
        // Use the visible camera and palettes of two gallery scenes. Render the
        // expected content in one pass at independently specified dimensions;
        // neither the reference layout nor the reference uses the export code.
        for(bool deep:{true,false}) {
            Scene s=deep?Scene{zoomUnits(preset(2),.105,.04,75),{},{1920,1080}}:
                         Scene{{"0","0","4.1",512,false,formulas[1]},{},{1440,960}};
            auto& colors=s.palette.colors;
            if(deep) {
                colors.palette=2;colors.saturation=112;colors.edits[7]=qRgb(255,163,100);
                s.palette.edits[2]=colors.edits;
            }
            const QSize target(3840,2160);
            const QRect content=deep?QRect(0,0,3840,2160):QRect(300,0,3240,2160);
            require(exportRect(s.pixels,target)==content,"Wrong 4K content bounds");
            auto ref=deep?orbit(s.view):std::vector<Point>{};
            ColorRange range=rangeOf(gpu.render(s.view,s.pixels.width(),s.pixels.height(),ref));
            QImage full(target,QImage::Format_RGB32);full.fill(exportMatte);
            {
                int w=content.width(),h=content.height();
                auto grid=gpu.render(s.view,w,h,ref);
                auto rgb=colorize(grid,w,h,colors,false,&range);
                for(int y=0;y<h;++y)
                    std::copy_n(rgb.constScanLine(y),w*4,full.scanLine(y)+content.x()*4);
                // Spot-check the monolithic deep reference in world coordinates
                // against direct MPFR, including the centre and the four corners.
                if(deep)for(int j=0;j<5;j++)for(int i=0;i<5;i++) {
                    int x=i*(w-1)/4, y=j*(h-1)/4;
                    require(grid.pixels[y*w+x].iter==sample(s.view,w,h,x,y).iter,"MPFR framing probe");
                }
            }
            ExportOptions o;o.size=target;o.limit=s.view.limit;
            for(int fmt=0;fmt<(deep?1:2);++fmt) {
                o.jpeg=fmt==1;o.quality=95;
                QString name=deep?"snowflake-4k.png":(o.jpeg?"julia-4k.jpg":"julia-4k.png");
                o.path=dir.filePath(name);
                QElapsedTimer clock;clock.start();
                int bands=run(s,range,o);
                double elapsed=clock.nsecsElapsed()/1e6;
                require(bands>1,"Band test did not exercise multiple bands");
                QImage decoded(o.path,o.jpeg?"JPEG":"PNG");
                auto result=difference(decoded,o.jpeg?referenceJPEG(full,o.quality):full);
                QJsonObject data{{"file",name},{"source",QJsonArray{s.pixels.width(),s.pixels.height()}},
                    {"output",QJsonArray{3840,2160}},{"content_xywh",QJsonArray{content.x(),0,content.width(),2160}},
                    {"limit",o.limit},{"samples_per_axis",o.samples},{"elapsed_ms",elapsed},{"bands",bands},
                    {"bytes",QFileInfo(o.path).size()},{"compared_pixels",3840*2160},
                    {"reference",o.jpeg?"single full render encoded as JPEG95":"single full RGB render"},
                    {"different_pixels",result.changed}};
                if(deep)data["independent_mpfr_iteration_probes"]=25;
                if(o.jpeg) {
                    double high=difference(decoded,full).meanChannel;
                    o.path=tmp.filePath("low.jpg");o.quality=35;
                    run(s,range,o);
                    double low=difference(QImage(o.path,"JPEG"),full).meanChannel;
                    data["jpeg95_mean_abs_channel_error_vs_rgb"]=high;
                    data["jpeg35_mean_abs_channel_error_vs_rgb"]=low;
                    data["jpeg35_bytes"]=QFileInfo(o.path).size();
                    require(high<low&&QFileInfo(o.path).size()<data["bytes"].toInteger(),"JPEG quality ineffective");
                }
                images.append(data);
                require(!result.changed,"Export differs from one-pass reference: "+name);
            }
        }

        // The source spans y=-1..1. After rounding the fitted height to 7,
        // the top/bottom pixel centres still lie at ±6/7, not ±9/11.
        Scene probe{{"0","0","3",128,false,{"y","0","z+1","abs(im(c))>0.84"}},{},{3,2}};
        ExportOptions o;o.path=tmp.filePath("проба.png");o.size={11,11};o.limit=128;
        require(exportRect(probe.pixels,o.size)==QRect(0,2,11,7),"Rounded fit");
        for(bool gpuPath:{false,true}) {
            if(gpuPath){probe.view.formula=formulas[1];probe.view.formula.a=probe.view.formula.b=0;}
            run(probe,{},o);
            QImage odd(o.path,"PNG");require(odd.size()==o.size,"Rounded file size");
            // Julia with k=0 escapes exactly outside the unit circle. For
            // x=6/11 the rounded and unrounded y conventions straddle it.
            require(odd.pixel(7,1)==exportMatte && odd.pixel(7,9)==exportMatte &&
                    odd.pixel(7,2)!=odd.pixel(7,5) && odd.pixel(7,8)!=odd.pixel(7,5),
                    "Vertical extent shifted at odd resolution");
        }
        report["odd_aspect_cpu_gpu_probes"]=true;

        Scene cpu{{"0.03","0.02","3.9",128,false,{"Шаг","c","z+i+0.177","abs(z)>2.1"}},{},{701,431}};
        ColorRange range{.5f,2.f};
        o.size=cpu.pixels;o.samples=2;o.limit=3;
        int bands=run(cpu,range,o);
        require(bands>1,"CPU supersampling needs multiple bands");
        View exact=cpu.view;exact.limit=o.limit;
        auto fine=formulaRender(exact,1402,862);
        auto rgb=colorize(fine,1402,862,cpu.palette.colors,false,&range);
        auto aa=difference(average(rgb,2),QImage(o.path,"PNG"));
        report["cpu_2x2_linear_aa_max_channel_error"]=aa.maxChannel;
        require(aa.maxChannel<=1,"CPU bands, supersampling or limit mismatch");
        QImage limited(o.path,"PNG");o.limit=5;run(cpu,range,o);
        require(difference(limited,QImage(o.path,"PNG")).changed>0,"Iteration limit ineffective");

        Scene motif{carpetHome(),{},{377,239}};
        motif.view.pattern={5,(1u<<6)|(1u<<12)|(1u<<18)};
        o.size=motif.pixels;o.samples=3;o.patternDetail=1;run(motif,{},o);
        QImage detailed(o.path,"PNG");o.patternDetail=4;run(motif,{},o);
        int changed=difference(detailed,QImage(o.path,"PNG")).changed;
        report["pattern_detail_changed_pixels"]=changed;
        require(changed>0,"Pattern detail ineffective");

        auto bytes=[&]{
            QFile f(o.path);require(f.open(QIODevice::ReadOnly),"Cannot read probe file");
            return f.readAll();
        };
        auto old=bytes();
        o.size={1920,1080};o.samples=4;
        bool stop=false;
        auto cancelled=exportImage(gpu,motif,{},o,[&]{return stop;},[&](int percent){if(percent>=10)stop=true;});
        require(stop&&cancelled.cancelled&&bytes()==old,"Cancellation changed destination");
        report["cancelled_existing_file_intact"]=true;
        report["passed"]=true;
    } catch(const std::exception& e) {report["error"]=QString::fromUtf8(e.what());}
    report["images"]=images;
    QFile out(dir.filePath("export.json"));
    auto json=QJsonDocument(report).toJson();
    if(!out.open(QIODevice::WriteOnly)||out.write(json)!=json.size())return 2;
    return report["passed"].toBool()?0:3;
}

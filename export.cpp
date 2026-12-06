#include "export.h"
#include "formula.h"
#include "examples.h"
#include <QColorSpace>
#include <QImageWriter>
#include <QSaveFile>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>

QRect exportRect(QSize src,QSize dst) {
    if(src.isEmpty() || dst.isEmpty())return {};
    int w=dst.width(), h=dst.height();
    // Fit the entire physical frame. Integer division centres odd margins
    // with at most one extra pixel on the right or at the bottom.
    if(qint64(w)*src.height() > qint64(h)*src.width())
        w=std::max(1,int((qint64(h)*src.width()+src.height()/2)/src.height()));
    else h=std::max(1,int((qint64(w)*src.height()+src.width()/2)/src.width()));
    return {(dst.width()-w)/2,(dst.height()-h)/2,w,h};
}

QString exportError(QSize src,const ExportOptions& o) {
    if(src.isEmpty())return "Исходный кадр пуст.";
    if(o.size.isEmpty() || std::max(o.size.width(),o.size.height())>maxExportSide)
        return "Укажите размеры от 1 до 16 384 пикселей.";
    if(qint64(o.size.width())*o.size.height()>maxExportPixels)
        return "Изображение слишком велико. Уменьшите его до 100 мегапикселей.";
    if(o.samples<1||o.samples>4)return "Проверьте уровень сглаживания.";
    if(o.limit<1||o.limit>4096)return "Укажите от 1 до 4096 итераций.";
    if(o.patternDetail!=1&&o.patternDetail!=2&&o.patternDetail!=4)
        return "Проверьте детализацию узора.";
    if(o.jpeg&&(o.quality<1||o.quality>100))return "Укажите качество JPEG от 1 до 100.";
    return {};
}

namespace {
// Average colour samples after decoding sRGB. The table gives a lower
// estimate, followed by one threshold comparison for correct 8-bit rounding.
struct Transfer {
    std::array<double,256> linear, midpoint;
    std::array<unsigned char,65536> encoded;
    Transfer() {
        auto decode=[](double u) {
            return u<=.04045 ? u/12.92 : std::pow((u+.055)/1.055,2.4);
        };
        for(int c=0;c<=255;++c) {
            linear[c]=decode(c/255.);
            midpoint[c]=decode((c+.5)/255.);
        }
        int c=0;
        for(int i=0;i<65536;++i){
            while(i/65535.>=midpoint[c])++c;
            encoded[i]=c;
        }
    }
    int encode(double x)const {
        int c=encoded[std::clamp(int(x*65535.),0,65535)];
        return c+(x+1e-15>=midpoint[c]);
    }
};

void compose(QImage& output,QPoint origin,const QImage& samples,int factor) {
    static const Transfer t;
    const int w=samples.width()/factor;
    for(int y=0;y<samples.height()/factor;++y) {
        auto dst=reinterpret_cast<QRgb*>(output.scanLine(origin.y()+y))+origin.x();
        if(factor==1){
            std::memcpy(dst,samples.constScanLine(y),size_t(w)*sizeof(QRgb));
            continue;
        }
        const QRgb* rows[4];
        for(int j=0;j<factor;++j)
            rows[j]=reinterpret_cast<const QRgb*>(samples.constScanLine(factor*y+j));
        const double area=1./(factor*factor);
        for(int x=0;x<w;++x) {
            double r=0,g=0,b=0;
            for(int j=0;j<factor;++j) for(int i=0;i<factor;++i) {
                QRgb rgb=rows[j][x*factor+i];
                r+=t.linear[qRed(rgb)];g+=t.linear[qGreen(rgb)];b+=t.linear[qBlue(rgb)];
            }
            dst[x]=qRgb(t.encode(r*area),t.encode(g*area),t.encode(b*area));
        }
    }
}

// Interrupt a long PNG/JPEG write between encoder blocks. QSaveFile
// discards its temporary file until commit, including on cancellation.
class Output : public QSaveFile {
    const std::function<bool()>& cancel;
protected:
    qint64 writeData(const char* bytes,qint64 n) override {
        if(cancel && cancel())return -1;
        return QSaveFile::writeData(bytes,n);
    }
public:
    Output(const QString& path,const std::function<bool()>& stop):QSaveFile(path),cancel(stop){}
};
}

ExportResult exportImage(Gpu& gpu,const Scene& src,ColorRange range,const ExportOptions& o,
                         std::function<bool()> cancel,std::function<void(int)> progress) {
    ExportResult res;
    auto cancelled=[&] {return res.cancelled=(cancel && cancel());};
    auto update=[&](int value){if(progress)progress(value);};
    try {
        res.error=exportError(src.pixels,o);
        if(!res.error.isEmpty()||cancelled())return res;
        Output file(o.path,cancel);
        if(!file.open(QIODevice::WriteOnly))return {"Не удалось создать файл. "+file.errorString()};
        QImageWriter writer(&file,o.jpeg?"jpeg":"png");
        if(!writer.canWrite())return {"Формат недоступен. "+writer.errorString()};
        if(o.jpeg)writer.setQuality(o.quality);
        update(0);
        View view=src.view;
        if(!view.carpet)view.limit=o.limit;
        const bool classic=!view.carpet&&mandelbrot(view.formula);
        const bool cpu=!view.carpet&&!classic&&(!simpleGpuFormula(view.formula)||formulaDeep(view));
        auto ref=classic&&std::stod(view.width)<1e-7 ? orbit(view) : std::vector<Point>{};
        const QRect rect=exportRect(src.pixels,o.size);
        const int aa=o.samples, w=rect.width()*aa, h=rect.height()*aa;
        // Keep the same vertical span even when the fitted rectangle's
        // dimensions round to whole pixels. Its width in world units never changes.
        const double yFactor=(double(w)*src.pixels.height())/(double(h)*src.pixels.width());
        QImage raster(o.size,QImage::Format_RGB32);
        if(raster.isNull())throw std::bad_alloc();
        raster.setColorSpace(QColorSpace::SRgb);
        raster.fill(exportMatte);
        // No full-size supersampled buffer. Split on complete AA rows.
        int budget=cpu?(formulaDeep(view)?4096:65536):1048576;
        int strip=std::max(1,budget/(w*aa));
        for(int start=0;start<rect.height();start+=strip) {
            if(cancelled())return res;
            int first=start*aa, rows=aa*std::min(strip,rect.height()-start);
            Frame frame=cpu?formulaBand(view,w,h,first,rows,cancel,yFactor)
                           :gpu.renderBand(view,w,h,first,rows,ref,cancel,yFactor,float(o.patternDetail*aa));
            if(cancelled())return res;
            if(frame.pixels.size()!=size_t(w)*rows)return {"Неполный расчёт изображения."};
            for(size_t i=0;i<frame.pixels.size();++i) {
                auto& p=frame.pixels[i];
                if(p.iter!=UINT32_MAX && std::isfinite(p.smooth))continue;
                if(classic) {
                    if(cancelled())return res;
                    p=sample(view,w,h,int(i%w),first+int(i/w),yFactor);
                } else ++res.invalid;
            }
            auto part=colorize(frame,w,rows,src.palette.colors,view.carpet,&range);
            compose(raster,rect.topLeft()+QPoint(0,start),part,aa);
            ++res.bands;
            update(95*(first+rows)/h);
        }
        if(cancelled())return res;
        bool ok=writer.write(raster);
        if(cancelled())return res;
        if(!ok)return {"Не удалось записать изображение. "+writer.errorString()};
        if(!file.commit())return {"Не удалось сохранить изображение. "+file.errorString()};
        update(100);
    } catch(const std::bad_alloc&) {
        res.error="Недостаточно памяти. Уменьшите разрешение или сглаживание.";
    } catch(const std::exception& e) {
        res.error=QString::fromUtf8(e.what());
    }
    return res;
}

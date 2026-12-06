#pragma once
#include "core.h"
#include "color.h"
#include "formula.h"
#include "examples.h"
#include <QtWidgets>
#include <QThreadPool>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <optional>

class Canvas : public QWidget {
    struct Layer {
        View view;
        Frame data;
        QImage image;
        ColorRange range;
        int errors=0, id=0;
        void recolor(const Colors& c) {
            image=colorize(data,image.width(),image.height(),c,view.carpet,&range);
        }
    };
    using Image=std::shared_ptr<Layer>;
    Image preview, sharp;
    Gpu& gpu;
    QThreadPool worker;
    QTimer tick;
    QElapsedTimer clock;
    std::atomic<int> epoch{0};
    int sequence=0, wheelSign=0;
    bool busy=false, busyFull=false, moving=false, ready=false, dragging=false, paused=false;
    double lastChange=0, started=0, nextPreview=0, previewCost=15;
    static constexpr double duration=165;
    QPointF drag;
    View from, last[2]={preset(1),carpetHome()};
    QSize locked;
    struct Previous { View view; QSize lock; std::optional<PaletteState> palette; };
    std::vector<Previous> history;
    Colors colors;
    std::optional<ColorRange> range;

    double now() const {return clock.nsecsElapsed()/1e6;}
    View at(double time) const {
        if(!moving || time>=started+duration)return v;
        double remain=std::clamp(1-(time-started)/duration,0.,1.);
        return between(from,v,1-remain*remain);
    }
    void remember(std::optional<PaletteState> palette={}) {
        history.push_back({v,locked,palette});
        if(history.size()>512)history.erase(history.begin());
    }
    void change(bool reset=false) {
        paused=false;
        lastChange=now();last[v.carpet]=v;
        if(reset || busyFull) ++epoch;
        if(reset) {
            preview.reset();sharp.reset();range.reset();moving=false;nextPreview=0;wheelSign=0;
        }
        ready=false;
        if(changed)changed(!history.empty());
        if(status)status(cpu(v) ? (formulaDeep(v)?"Высокая точность · CPU (MPFR) · Esc — остановить"
                                               :"Расчёт формулы · CPU · Esc — остановить")
                               :"Уточняем изображение…");
        bool first=!tick.isActive();
        if(first)tick.start();
        advance(first || reset);
    }
    void advance(bool paint=false) {
        if(paused)return;
        double t=now();
        if(moving && t>=started+duration)moving=false;
        if(!busy&&!ready) {
            bool settled=(!moving || t>=started+duration-30) && (!dragging || t>lastChange+90);
            if(preview && settled) request(v,true);
            else if(t>=nextPreview || !preview) {
                // Overscan and prediction leave room for zooming out while the GPU is busy.
                auto ahead=at(t+std::clamp(previewCost+10.,16.,60.));
                request(zoom(ahead,0,0,1/1.62),false);
                nextPreview=t+20;
            }
        }
        if(ready&&!moving){tick.stop();paint=true;}
        if(!moving && busy && !dragging)tick.stop(); // render callback resumes scheduling
        // Input and completed GPU jobs can arrive at unrelated frequencies.
        // Let the animation timer pace the transformed frames.
        if(paint) update();
    }
    void request(View scene, bool full) {
        busy=true;busyFull=full;
        int token=epoch;
        double t0=now();
        QSize sizePx=pixels();
        const bool classic=!scene.carpet&&mandelbrot(scene.formula);
        const bool software=cpu(scene);
        const bool deep=classic && std::stod(scene.width)<1e-7;
        if(!full) {
            sizePx=sizePx*(scene.carpet ? 1.20 : deep ? .34 : .48);
            const int cap=software?(formulaDeep(scene)?32:196):2600;
            if(std::max(sizePx.width(),sizePx.height())>cap)sizePx.scale(cap,cap,Qt::KeepAspectRatio);
            if(software)scene.limit=std::min(scene.limit,128);
        }
        const auto style=colors;
        const auto frozen=range;
        worker.start([=,this] {
            auto stale=[&]{return epoch!=token;};
            Image reply;
            QString error;
            try {
                int w=std::max(1,sizePx.width()), h=std::max(1,sizePx.height());
                auto path=deep?orbit(scene):std::vector<Point>{};
                auto layer=std::make_shared<Layer>();
                layer->view=scene;
                layer->data=software ? formulaRender(scene,w,h,stale) : gpu.render(scene,w,h,path,stale);
                auto& pixels=layer->data.pixels;
                if(!stale() && !pixels.empty()) {
                    if(full&&!scene.carpet) {
                        for(size_t i=0;i<pixels.size();++i) {
                            if(pixels[i].iter!=UINT32_MAX)continue;
                            if(stale())break;
                            if(++layer->errors<=1024&&classic)pixels[i]=sample(scene,w,h,i%w,i/w);
                        }
                    }
                    if(!scene.carpet)
                        layer->range=!full&&frozen?*frozen:rangeOf(layer->data);
                    layer->image=colorize(layer->data,w,h,style,scene.carpet,&layer->range);
                    reply=layer;
                }
            } catch(const std::exception& e){error=QString::fromUtf8(e.what());}
            QMetaObject::invokeMethod(this,[=,this] {
                busy=busyFull=false;
                if(token!=epoch){advance(true);return;}
                if(!error.isEmpty() || !reply) {
                    tick.stop();status("Ошибка расчёта · "+error);return;
                }
                reply->id=++sequence;
                if(colors!=style)reply->recolor(colors);
                if(full) {
                    ready=true; sharp=reply; range=reply->range;
                    if(preview&&!v.carpet) {
                        preview->range=*range;
                        preview->recolor(colors);
                    }
                    QString method=software?(formulaDeep(scene)?"CPU · MPFR":"CPU · FP64"):
                                   (deep?"MPFR + Vulkan":classic?"FP64 + DD":"Vulkan");
                    if(!software)method+=QString("   •   GPU %1 мс").arg(reply->data.gpuMs,0,'f',1);
                    auto info=QString("%1 × %2   •   %3   •   Кадр %4 мс")
                        .arg(sizePx.width()).arg(sizePx.height()).arg(method).arg(qRound64(now()-lastChange));
                    if(reply->errors>(classic?1024:0))info=classic?"Розовый цвет — ошибка точности. Сместите центр.":
                        "Ярко-розовые точки — неопределённые значения формулы";
                    status(info);
                } else {
                    previewCost=.5*previewCost+.5*(now()-t0);
                    if(!range)range=reply->range;
                    preview=reply;
                }
                advance(!moving);
            },Qt::QueuedConnection);
        });
    }
    QRectF placement(const Image& layer,const View& scene) const {
        if(!layer)return {};
        double cw=area().width();
        double w=cw*widthRatio(layer->view,scene);
        if(w<.1 || w>width()*128.)return {};
        double h=w*layer->image.height()/layer->image.width();
        Point shift=offsetOf(layer->view,scene);
        return {(width()-w)/2.+cw*shift.re,(height()-h)/2.-cw*shift.im,w,h};
    }
protected:
    void paintEvent(QPaintEvent*) override {
        const auto scene=at(now());
        const bool full=ready&&!moving;
        double coverage=0;
        int imageId=0;
        {
            QPainter p(this);
            QRectF area=this->area();
            if(locked.isValid()){
                p.fillRect(rect(),QColor("#080c17"));
                p.setClipRect(area);p.setRenderHint(QPainter::SmoothPixmapTransform);
            }
            if(full){
                p.drawImage(area,sharp->image);
                imageId=sharp->id;coverage=1;
            } else {
                p.setRenderHint(QPainter::SmoothPixmapTransform);
                const QRectF pb=placement(preview,scene), sb=placement(sharp,scene);
                auto covered=[&](QRectF r){
                    QRectF c=r.intersected(area);
                    return c.isEmpty()?0.:c.width()*c.height()/(area.width()*area.height());
                };
                coverage=covered(pb)+covered(sb)-covered(pb.intersected(sb));
                bool useSharp=sharp&&sb.contains(area)&&sb.width()<width()*2.;
                if(coverage<1)p.fillRect(rect(),QColor("#090d1d"));
                if(sharp && !sb.isEmpty() && (useSharp || !pb.contains(area))) {
                    p.drawImage(sb,sharp->image);imageId=sharp->id;
                }
                if(!useSharp&&preview&&!pb.isEmpty()) {
                    p.drawImage(pb,preview->image);imageId=preview->id;
                }
            }
        }
        if(painted)painted(scene,full,imageId,std::clamp(coverage,0.,1.));
    }
    void resizeEvent(QResizeEvent*) override {
        if(locked.isValid()) {update();return;}
        ++epoch;change();
    }
    void wheelEvent(QWheelEvent *e) override {
        int amount=e->angleDelta().y();
        if(!amount)amount=e->pixelDelta().y()*2;
        if(amount)scale(e->position(),std::clamp(amount,-960,960),2,true);
        e->accept();
    }
    void mousePressEvent(QMouseEvent *e) override {
        if(e->button()==Qt::LeftButton) {
            drag=e->position();dragging=false;setCursor(Qt::ClosedHandCursor);
        }
    }
    void mouseMoveEvent(QMouseEvent *e) override {
        if(!(e->buttons()&Qt::LeftButton))return;
        auto d=e->position()-drag;
        if(d.isNull())return;
        if(!dragging)remember();
        drag=e->position();dragging=true;wheelSign=0;
        v=pan(at(now()),-d.x()/area().width(),d.y()/area().width());
        moving=false;change();
    }
    void mouseReleaseEvent(QMouseEvent* e) override {
        dragging=false;setCursor(Qt::OpenHandCursor);
        if(e->button()==Qt::RightButton && !v.carpet && inspectPoint && area().contains(e->position())){
            if(!ready || moving) {
                QToolTip::showText(e->globalPosition().toPoint(),"Дождитесь полного кадра или нажмите F1 для ручного ввода",this);
                return;
            }
            inspectPoint(e->position());
        }
    }
    void mouseDoubleClickEvent(QMouseEvent *e) override {
        if(e->button()==Qt::LeftButton){scale(e->position(),240);mousePressEvent(e);}
    }
public:
    View v=preset(1);
    std::function<void(QPointF)> inspectPoint;
    static bool cpu(const View& scene) {
        return !scene.carpet&&!mandelbrot(scene.formula)&&(!simpleGpuFormula(scene.formula)||formulaDeep(scene));
    }
    QSize pixels() const {return locked.isValid()?locked:size()*devicePixelRatioF();}
    QRectF area() const {
        if(!locked.isValid())return rect();
        QSizeF fit=QSizeF(locked).scaled(size(),Qt::KeepAspectRatio);
        return {(width()-fit.width())/2,(height()-fit.height())/2,fit.width(),fit.height()};
    }
    bool pinned() const {return locked.isValid();}
    View other() const {return last[!v.carpet];}
    QImage result() const {return ready&&!moving ? sharp->image : QImage();}
    ColorRange colorRange() const {return range.value_or(ColorRange{});}
    // Vulkan resources are owned by one worker, including during an export.
    void queue(std::function<void()> task) { worker.start(std::move(task)); }
    void fitWindow() {
        if(!pinned())return;
        remember();locked={};change(true);
    }
    std::function<void(const PaletteState&)> restoredPalette;
    void restore(View next,QSize dimensions,const PaletteState& pal,const View* other,
                 const PaletteState& prior) {
        if(other){history.clear();last[!next.carpet]=*other;}
        else remember(prior);
        locked=dimensions;colors=pal.colors;
        restoredPalette(pal);
        select(next,false);
    }
    void pause() {
        if(paused){change();return;}
        if(ready)return;
        ++epoch;paused=true;moving=false;tick.stop();update();
        status("Расчёт остановлен · Esc — продолжить");
    }
    std::function<void(bool)> changed;
    std::function<void(QString)> status;
    std::function<void(const View&,bool,int,double)> painted;
    explicit Canvas(Gpu& g):gpu(g) {
        worker.setMaxThreadCount(1);
        clock.start();
        tick.setInterval(7);tick.setTimerType(Qt::PreciseTimer);
        connect(&tick,&QTimer::timeout,this,[this]{advance(true);});
        setAttribute(Qt::WA_OpaquePaintEvent);setCursor(Qt::OpenHandCursor);
    }
    ~Canvas() override {++epoch;worker.waitForDone();}
    void select(View next,bool save=true) {
        if(save&&next!=v)remember();
        v=next;change(true);
    }
    void mode(bool carpet) { if(v.carpet!=carpet)select(last[carpet]); }
    void home(Formula f) {
        auto next=v.carpet?carpetHome():preset(0);
        next.pattern=v.pattern; next.formula=f;
        if(!v.carpet&&!mandelbrot(f)) {
            next.re="0"; next.limit=256;
            if(simpleGpuFormula(f)==2) {next.re="-0.5";next.im="-0.55";}
        }
        // Ensure the entire set fits even in a very wide window.
        double span=mandelbrot(f)?2.4:3.6;
        if(!v.carpet&&5.*area().height()/area().width()<span)
            next=zoom(next,0,0,5.*area().height()/(area().width()*span));
        select(next);
    }
    void home(){home(v.formula);}
    void undo() {
        if(history.empty())return;
        auto old=history.back();history.pop_back();
        locked=old.lock;
        if(old.palette){colors=old.palette->colors;restoredPalette(*old.palette);}
        select(old.view,false);
    }
    void scale(QPointF pos,int units,unsigned base=2,bool wheel=false) {
        double t=now();
        if(!area().contains(pos))return;
        auto p=(pos-area().center())/area().width();
        auto next=zoomUnits(v,p.x(),-p.y(),units,base);
        if(next.carpet) {
            // Absolute scale is free. Retain guard digits at large off-centre coordinates.
            auto d=offsetOf(carpetHome(),next);
            if(std::max(std::abs(d.re),std::abs(d.im))>1e200) {
                status("Предел точности для этого центра. Нажмите «К началу»."); return;
            }
        } else if(std::stod(next.width)<5e-60 || std::stod(next.width)>5e60) {
            status("Достигнута граница масштаба прототипа");return;
        }
        int dir=units>0?1:-1;
        if(!wheel || dir!=wheelSign || t-lastChange>220)remember();
        wheelSign=wheel?dir:0;
        from=at(t);v=next;started=t;moving=true;change();
    }
    void step(int dir,unsigned base=2) {scale({width()/2.,height()/2.},dir*240,base);}
    void palette(const Colors& c) {
        colors=c;
        if(sharp)sharp->recolor(c);
        if(preview)preview->recolor(c);
        update();
    }
    void iterations(int count) {
        if(v.limit==count || v.carpet)return;
        remember();v.limit=count;wheelSign=0;change();
    }
    void parameter(int index,double value) {
        if(wheelSign!=3+index || now()-lastChange>250)remember();
        wheelSign=3+index;
        (index?v.formula.b:v.formula.a)=value;
        // Keep the old image while a new parameter is being evaluated.
        ++epoch;preview.reset();range.reset();moving=false;change();
    }
};

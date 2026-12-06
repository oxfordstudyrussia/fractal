#include "motion.h"
#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMouseEvent>
#include <QPixmap>
#include <QSaveFile>
#include <QTimer>
#include <QWidget>
#include <QWheelEvent>
#include <algorithm>
#include <cmath>

namespace {
const char* names[]={"overview","deep","carpet","spirals-wheel","deep-wheel","carpet-wheel"};
const QString folder="results/stage2";

QJsonObject stats(std::vector<double> x) {
    if(x.empty()) return {};
    std::sort(x.begin(),x.end());
    size_t n=x.size();
    return {{"median",(x[(n-1)/2]+x[n/2])*.5},{"p95",x[(95*n+99)/100-1]},
            {"min",x.front()},{"max",x.back()}};
}
}

struct MotionTest::Impl : QObject {
    QWidget* canvas;
    std::function<void(View)> select;
    std::function<View()> view;
    std::function<void()> undo;
    QJsonObject report;
    QJsonArray results;
    QTimer input;
    QElapsedTimer timer;
    enum State { Idle, Loading, Wheel, Settling } state=Idle;
    int scene=0, firstId=0;
    int half=0,interval=0,delta=0;
    View initial, midway;
    double startWidth=0;
    QPointF anchor;
    QSize size;
    struct Paint {double ms, width; int image; bool full; double coverage;};
    std::vector<Paint> paints;
    std::vector<double> events;
    bool passed=true;

    double now() const {return timer.nsecsElapsed()/1e6;}
    bool save() {
        report["scenes"]=results;
        QSaveFile file(folder+"/motion.json");
        auto json=QJsonDocument(report).toJson();
        return file.open(QIODevice::WriteOnly) && file.write(json)==json.size() && file.commit();
    }
    void start() {
        report["complete"]=false;
        report["scope"]="End of Qt paintEvent, not monitor presentation. Motion intervals between consecutive changed widths from first through last input. p95 by nearest rank.";
        report["trace_columns"]=QJsonArray{"elapsed_ms","width_over_start","image_id","native_frame","coverage"};
        input.setTimerType(Qt::PreciseTimer);
        connect(&input,&QTimer::timeout,this,[this]{scroll();});
        QTimer::singleShot(200,this,[this]{
            if(!QDir().mkpath(folder)||!save()) return QCoreApplication::exit(2);
            load();
        });
        QTimer::singleShot(60000,this,[this]{
            report["timeout_in"]=QString::fromLatin1(names[scene]);
            save();
            QCoreApplication::exit(3);
        });
    }
    void load() {
        bool notches=scene>=3;
        half=notches ? 16 : 120;
        interval=notches ? 110 : 16;
        delta=notches ? 120 : 16;
        initial=scene%3==2 ? carpetHome() : preset(scene==0 ? 0 : scene==3 ? 1 : 2);
        startWidth=std::stod(initial.width);
        paints.clear();paints.reserve(2048);
        events.clear();events.reserve(2*half);
        state=Loading;
        select(initial);
        canvas->update();
    }
    void begin() {
        size=canvas->size();
        anchor={size.width()*.5,size.height()*.5};
        // Aim the overview at a boundary point, so the zoom doesn't enter a flat interior.
        if(scene==0) {
            Point shift=offsetOf(preset(2),initial);
            anchor+=QPointF(shift.re,-shift.im)*size.width();
        }
        if(scene==5)anchor+=QPointF(size.width()*.31,-size.height()*.23);
        state=Wheel;
        timer.start();
        input.start(interval);
        scroll();
    }
    void scroll() {
        int n=int(events.size());
        int direction=(scene==2 || scene>=3 ? -1 : 1)*(n<half ? 1 : -1);
        QWheelEvent e(anchor,canvas->mapToGlobal(anchor),{},QPoint(0,direction*delta),
                      Qt::NoButton,Qt::NoModifier,Qt::NoScrollPhase,false);
        events.push_back(now());
        QCoreApplication::sendEvent(canvas,&e);
        if(n==half-1) midway=view();
        if(n==2*half-1) {input.stop();state=Settling;}
    }
    void painted(const View& displayed,bool full,int id,double coverage) {
        if(state==Idle) return;
        if(state==Loading) {
            if(full && displayed==initial) {
                firstId=id;state=Idle;
                QTimer::singleShot(0,this,[this]{begin();});
            }
            return;
        }
        paints.push_back({now(),std::stod(displayed.width)/startWidth,id,full,coverage});
        if(state==Settling && full) {
            state=Idle;
            QTimer::singleShot(0,this,[this]{finish();});
        }
    }
    void drag(QPointF from,QPointF to) {
        auto send=[this](QEvent::Type type,QPointF pos,Qt::MouseButton button,Qt::MouseButtons held) {
            QMouseEvent e(type,pos,canvas->mapToGlobal(pos),button,held,Qt::NoModifier);
            QCoreApplication::sendEvent(canvas,&e);
        };
        send(QEvent::MouseButtonPress,from,Qt::LeftButton,Qt::LeftButton);
        send(QEvent::MouseMove,to,Qt::NoButton,Qt::LeftButton);
        send(QEvent::MouseButtonRelease,to,Qt::LeftButton,Qt::NoButton);
    }
    void finish() {
        QJsonArray trace, inputs;
        std::vector<double> gaps,coverage,stepPct;
        double prevWidth=1,prevTime=0,firstMove=0;
        int changes=0,zoomIn=0,previews=0,id=firstId;
        for(const auto& p:paints) {
            trace.append(QJsonArray{p.ms,p.width,p.image,p.full,p.coverage});
            if(p.ms>events.back()) continue; // retain the settling tail only in the raw trace
            coverage.push_back(p.coverage);
            if(p.image!=id && !p.full && p.coverage>0) ++previews;
            id=p.image;
            if(p.width==prevWidth) continue;
            zoomIn+=p.width<prevWidth;
            stepPct.push_back(100*(std::max(p.width,prevWidth)/std::min(p.width,prevWidth)-1));
            if(changes++) gaps.push_back(p.ms-prevTime);
            else firstMove=p.ms;
            prevWidth=p.width;prevTime=p.ms;
        }
        for(double t:events) inputs.append(t);
        const QSize physical=size*canvas->devicePixelRatioF();
        const double duration=events.back()-events.front();
        const double midRatio=std::stod(midway.width)/startWidth;
        bool pngOk=scene!=2 || canvas->grab().save(folder+"/carpet.png");
        auto drift=[&](const View& a,const View& b) {
            auto d=offsetOf(a,b);
            return std::hypot(d.re,d.im)*physical.width();
        };
        auto end=view();
        double centerError=drift(end,initial);
        double widthError=std::abs(std::stod(end.width)/startWidth-1)*physical.width();
        Point center=offsetOf(midway,initial);
        QPointF cursor=(anchor-QPointF(size.width()*.5,size.height()*.5))/size.width();
        double focusError=std::hypot(center.re-(1-midRatio)*cursor.x(),
                                     center.im+(1-midRatio)*cursor.y())*physical.width()/midRatio;
        QPointF shift(81,-37);
        drag(anchor,anchor+shift);
        double panDistance=drift(view(),end);
        drag(anchor+shift,anchor);
        auto restored=view();
        double panError=drift(restored,end);
        select(end.carpet ? preset(0) : carpetHome());
        bool switched=view().carpet!=end.carpet;
        undo();
        bool restoredByUndo=view()==restored;
        bool ok=pngOk && switched && restoredByUndo && zoomIn>0 && zoomIn<changes && size==canvas->size()
            && initial.carpet==end.carpet && initial.limit==end.limit
            && std::abs(std::log2(midRatio)-(scene>=2 ? 8. : -8.))<1e-5
            && focusError<1e-5 && centerError<1e-5 && widthError<1e-5 && panDistance>1 && panError<1e-5;
        results.append(QJsonObject{
            {"scene",names[scene]}, {"passed",ok}, {"pixels",QJsonArray{physical.width(),physical.height()}},
            {"events_per_direction",half},{"requested_interval_ms",interval},{"angle_delta_magnitude",delta},
            {"duration_ms",duration}, {"changed_paints",changes}, {"changed_paints_per_second",1000.*changes/duration},
            {"first_motion_ms",firstMove-events.front()}, {"motion_interval_ms",stats(gaps)},
            {"step_magnitude_percent",stats(stepPct)}, {"midpoint_anchor_error_px",focusError},
            {"new_previews_during_motion",previews}, {"coverage_fraction",stats(coverage)},
            {"last_input_to_native_paint_ms",paints.back().ms-events.back()},
            {"midpoint_width_over_start",midRatio}, {"zoom_center_error_px",centerError},
            {"zoom_width_error_px",widthError}, {"pan_distance_px",panDistance},
            {"pan_return_error_px",panError}, {"mode_changed",switched}, {"undo_restored",restoredByUndo},
            {"input_ms",inputs}, {"trace",trace}
        });
        passed=passed && ok;
        if(scene==5) {
            report["complete"]=true;
            report["passed"]=passed;
            QCoreApplication::exit(save() && passed ? 0 : 1);
        } else {
            if(!save()) return QCoreApplication::exit(2);
            ++scene;
            load();
        }
    }
};

MotionTest::MotionTest(QWidget* canvas,std::function<void(View)> select,std::function<View()> view,
                       std::function<void()> undo,QString gpuName):impl(std::make_unique<Impl>()) {
    impl->canvas=canvas;
    impl->select=std::move(select);
    impl->view=std::move(view);
    impl->undo=std::move(undo);
    impl->report["gpu"]=gpuName;
}
MotionTest::~MotionTest()=default;
void MotionTest::start(){impl->start();}
void MotionTest::painted(const View& displayed,bool full,int id,double coverage) {
    impl->painted(displayed,full,id,coverage);
}

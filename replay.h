#pragma once
#include "workspace.h"

// Exercise the live Workspace, palette widgets and asynchronous Canvas, not
// just the JSON codec. A fresh process must regenerate the RGB values from
// parameters; .orbita stores neither cached iterations nor raster images.
inline Project gallery() {
    Scene julia{{"0","0","4.1",512,false,formulas[1]}, {}, {1440,960}};
    Scene snow{zoomUnits(preset(2),.105,.04,75), {}, {1920,1080}};
    snow.palette.colors.palette=2;
    snow.palette.colors.saturation=112;
    snow.palette.colors.edits[7]=qRgb(255,163,100);
    snow.palette.edits[2]=snow.palette.colors.edits;
    Scene motif{carpetHome(),{}, {1280,800}};
    motif.view.pattern={5, (1u<<6)|(1u<<7)|(1u<<13)|(1u<<17)|(1u<<18)};
    motif.view=pan(motif.view,.015,.031);
    motif.palette.colors.palette=3;
    motif.palette.colors.phase=8;
    motif.palette.edits[5][6]=qRgb(233,191,155);
    Scene custom{{"0","0","3.8",128,false,{"Лепестки","c","z^2+k+0.025*conj(z)","abs(z)>12",-.7269,.1889}},
                 {}, {960,640}};
    custom.palette.colors.palette=1;
    custom.palette.colors.reverse=true;custom.palette.colors.phase=13;
    return {julia,motif.view,{{"Жюлиа",julia},{"Снежинка вблизи",snow},
                              {"Мозаика 5 × 5",motif},{"Лепестки",custom}}};
}

inline int replay(Workspace& window,Canvas& canvas,bool write) {
    QDir folder("results/stage3");
    if(!QDir().mkpath(folder.path()))return 1;
    auto file=[&](QString name){return folder.filePath(name);};
    QFile log(file(write?"write.json":"read.json"));
    if(!log.open(QIODevice::WriteOnly))return 2;
    QJsonObject report{{"process",QCoreApplication::applicationPid()},{"write",write}};
    QJsonArray frames;
    auto ensure=[](bool ok,QString reason){if(!ok)throw std::runtime_error(reason.toStdString());};
    auto wait=[&] {
        QElapsedTimer t;t.start();
        while(true) {
            QApplication::processEvents();
            auto im=canvas.result();
            if(!im.isNull())return im;
            ensure(t.elapsed()<100000,"Full render timed out");
            QThread::msleep(3);
        }
    };
    auto checkFrame=[&](int i,bool bookmark) {
        auto image=wait();
        auto base=file(QString("frame-%1").arg(i));
        auto native=canvas.pixels();
        auto fit=canvas.area();
        ensure(native==image.size(),"Pixel dimensions");
        ensure(std::abs(fit.width()/fit.height()-double(native.width())/native.height())<.00001,"Crop differs");
        int changed=0;
        if(write)ensure(image.save(base+".png"),"Image write");
        else {
            QImage before(base+".png");
            ensure(before.size()==image.size(),"Image size");
            before=before.convertToFormat(QImage::Format_RGB32);
            for(int y=0;y<before.height();++y) {
                auto p=reinterpret_cast<const QRgb*>(before.constScanLine(y));
                auto q=reinterpret_cast<const QRgb*>(image.constScanLine(y));
                for(int x=0;x<before.width();++x)changed+=p[x]!=q[x];
            }
        }
        auto digest=QCryptographicHash::hash(QByteArrayView(reinterpret_cast<const char*>(image.constBits()),
                  image.sizeInBytes()),QCryptographicHash::Sha256).toHex();
        frames.append(QJsonObject{{"index",i},{"via_bookmark",bookmark},{"width",image.width()},
                                  {"height",image.height()},{"pixels",image.width()*image.height()},
                                  {"sha256_rgb32",QString::fromLatin1(digest)},{"changed_pixels",changed}});
        ensure(!changed,"Pixel mismatch");
    };
    try {
        auto examples=gallery();
        auto scenes=examples.bookmarks;
        Scene extra{carpetHome(),{}, {503,379}};
        extra.view.width="5e1000";extra.view.pattern={3,0b101000101};
        extra.palette.colors.repeats=3;extra.palette.colors.saturation=79;
        scenes.push_back({"Extreme",extra});
        Scene tiny{preset(2),{}, {80,54}};
        tiny.view.formula={"MPFR","0","z^2+c+0*i","abs(z)>16"};
        scenes.push_back({"CPU deep",tiny});
        window.resize(write?QSize(1450,870):QSize(1100,810));
        QApplication::processEvents();
        report["canvas_size"]=QJsonArray{canvas.width(),canvas.height()};
        for(int i=0;i<int(scenes.size());++i) {
            Project project=examples;project.current=scenes[i].scene;
            if(project.current.view.carpet)project.other=examples.current.view;
            auto path=file(QString("scene-%1.orbita").arg(i));
            if(write) {
                window.install(project,{});
                checkFrame(i,false);
                auto error=window.write(path);ensure(error.isEmpty(),error);
            } else {
                auto error=window.read(path);ensure(error.isEmpty(),error);
                checkFrame(i,false);
            }
            ensure(window.snapshot()==project,"Widget/project state mismatch");
        }
        // New, unpinned scene: capture the actual physical dimensions after
        // a wheel gesture. No size or aspect ratio is supplied to the writer.
        if(write) {
            window.install(Project{{preset(1),{},{}},carpetHome(),{}},{});
            QPointF anchor(.48*canvas.width(),.43*canvas.height());
            QWheelEvent e(anchor,canvas.mapToGlobal(anchor),{},QPoint(0,120),
                          Qt::NoButton,Qt::NoModifier,Qt::NoScrollPhase,false);
            QApplication::sendEvent(&canvas,&e);
            ensure(!canvas.pinned()&&canvas.v!=preset(1),"Fresh project setup");
            checkFrame(6,false);
            ensure(window.write(file("scene-6.orbita")).isEmpty(),"Fresh project write");
        } else {
            ensure(window.read(file("scene-6.orbita")).isEmpty(),"Fresh project load");
            ensure(canvas.pinned(),"Fresh project pixel lock");
            checkFrame(6,false);
        }
        if(!write) {
            ensure(window.read(file("scene-0.orbita")).isEmpty(),"Gallery load");
            for(int i=0;i<int(examples.bookmarks.size());++i) {
                auto before=window.scene();
                window.jump(i);
                ensure(window.scene()==examples.bookmarks[i].scene,"Bookmark state mismatch");
                checkFrame(i,true);
                canvas.undo();
                ensure(window.scene()==before,"Undo after bookmark mismatch");
            }
        }
        report["passed"]=true;
    } catch(const std::exception& e) {
        report["passed"]=false;report["error"]=QString::fromUtf8(e.what());
    }
    report["frames"]=frames;
    log.write(QJsonDocument(report).toJson());
    return report["passed"].toBool()?0:3;
}

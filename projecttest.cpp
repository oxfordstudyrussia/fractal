#include "project.h"
#include <QApplication>
#include <QComboBox>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>
#include <cmath>
#include <iostream>
#include <stdexcept>

namespace {
void check(bool ok,const char* what) {
    if(!ok)throw std::runtime_error(what);
}
void success(QString error) {
    if(!error.isEmpty())throw std::runtime_error(error.toStdString());
}
QByteArray bytes(QString path) {
    QFile f(path);
    check(f.open(QIODevice::ReadOnly),"file read");
    return f.readAll();
}
QJsonObject edit(QJsonObject obj,QString path,QJsonValue value) {
    int index=path.indexOf('.');
    if(index<0)obj[path]=value;
    else {
        auto field=path.left(index);
        obj[field]=edit(obj.value(field).toObject(),path.mid(index+1),value);
    }
    return obj;
}
}

int main(int argc,char** argv) {
    qputenv("QT_QPA_PLATFORM","offscreen");
    QApplication app(argc,argv);
    try {
        QTemporaryDir dir("./test-project-XXXXXX");
        check(dir.isValid(),"temporary directory");
        auto path=dir.filePath("Снежинка.orbita");
        Project original;
        original.current.view=zoomUnits(preset(2),.127,-.32,75);
        original.current.pixels={1823,911};
        original.other={"-3e-999","4e-1000","5e-1000",512,true};
        original.other.pattern={5,1u<<24};
        auto& palette=original.current.palette;
        palette.edits[0][4]=qRgb(127,65,95);
        palette.edits[7][3]=qRgb(0,0,0);
        palette.colors={7,47,3,129,true,palette.edits[7]};
        Scene custom=original.current;
        custom.view.formula={"Параметр k","c","z^2+k","abs(z)>4",std::nextafter(.156,1.),-0.};
        original.bookmarks.push_back({"Моя формула",custom});
        auto huge=original.other;
        huge.width="5e1000";
        original.bookmarks.push_back({"Узор",{huge,{},QSize(259,151)}});
        success(saveProject(path,original));
        Project restored;
        success(loadProject(path,restored));
        check(restored==original,"decimal, formula, pattern, palette, size or bookmark mismatch");
        check(std::signbit(restored.bookmarks[0].scene.view.formula.b),"negative zero lost");
        auto saved=bytes(path);
        Project invalid=original;
        invalid.bookmarks.push_back(original.bookmarks.front());
        check(!saveProject(path,invalid).isEmpty() && bytes(path)==saved,"duplicate bookmark save");
        invalid=original;
        invalid.current.palette.colors.edits={};
        check(!saveProject(path,invalid).isEmpty() && bytes(path)==saved,"inconsistent palette save");
        invalid=original;
        invalid.bookmarks[1].scene.view.width="0";
        check(!saveProject(path,invalid).isEmpty() && bytes(path)==saved,"invalid bookmark save");
        invalid=original;
        for(int i=2;i<128;++i) invalid.bookmarks.push_back({QString::number(i),custom});
        success(saveProject(path,invalid));
        Project large;
        success(loadProject(path,large));
        check(large==invalid,"128 bookmarks");
        invalid.bookmarks.push_back({"129",custom});
        check(!saveProject(path,invalid).isEmpty(),"bookmark capacity");

        int badFiles=0;
        auto reject=[&](const QByteArray& data) {
            QFile f(dir.filePath("broken.orbita"));
            check(f.open(QIODevice::WriteOnly) && f.write(data)==data.size(),"broken file fixture");
            f.close();
            ++badFiles;
            check(!loadProject(f.fileName(),restored).isEmpty(),"accepted invalid input");
            check(restored==original,"mutated state on invalid input");
        };
        reject(saved.left(saved.size()/2));
        reject(QByteArray(2*1024*1024+1,' '));
        auto json=QJsonDocument::fromJson(saved).object();
        auto rejectEdit=[&](QString path,QJsonValue val) {
            reject(QJsonDocument(edit(json,path,val)).toJson());
        };
        rejectEdit("version",2);
        rejectEdit("format","orbita-palette");
        rejectEdit("current.view.mode","unknown");
        rejectEdit("current.view.limit",1023);
        rejectEdit("current.view.re","NaN");
        rejectEdit("current.view.im",2);
        rejectEdit("current.view.width","-1");
        rejectEdit("current.view.width","0");
        rejectEdit("current.view.width","1e-1000");
        rejectEdit("other.re","1e1000");
        rejectEdit("other.width","1e9999999999");
        rejectEdit("other.pattern.side",4);
        rejectEdit("other.pattern.holes",0);
        rejectEdit("other.pattern.holes",1<<25);
        rejectEdit("other",json["current"].toObject().value("view"));
        rejectEdit("current.view.formula.step","unknown(z)");
        rejectEdit("current.view.formula.name",QString(65,'a'));
        rejectEdit("current.view.formula.a","inf");
        rejectEdit("current.view.formula.b","1000001");
        rejectEdit("current.pixels.height",0);
        rejectEdit("current.pixels",QJsonObject{{"width",8192},{"height",8192}});
        rejectEdit("current.palette.edits",QJsonArray{});
        rejectEdit("current.palette.phase",101);
        rejectEdit("current.palette.reverse",1);
        rejectEdit("bookmarks",QJsonArray{QJsonObject{{"name","Incomplete"}}});

        int calls=0;
        std::unique_ptr<QWidget> panel(palettePanel([&](Colors){++calls;}));
        showPalette(panel.get(),palette);
        check(calls==0 && paletteState(panel.get())==palette,"silent palette restore");
        auto combo=panel->findChild<QComboBox*>();
        check(combo && combo->itemText(0).endsWith('*'),"inactive edits missing");
        combo->setCurrentIndex(0);
        check(calls==1 && paletteState(panel.get()).colors.edits==palette.edits[0],"switch palette");
        showPalette(panel.get(),{});
        check(calls==1 && paletteState(panel.get())==PaletteState{} &&
              !combo->itemText(7).endsWith('*'),"stale project edits");
        std::cout<<"Project round-trip, 128 bookmarks, palette restore, safe save and "
                 <<badFiles<<" invalid files passed.\n";
    } catch(const std::exception& e) {
        std::cerr<<e.what()<<"\n";
        return 1;
    }
}

#pragma once
#include "workspace.h"
#include "equation.h"

// Called only in a dedicated --modes-test process. Wait for each finished
// Canvas frame so changes in widget state alone cannot pass the test.
inline bool checkModes(Workspace& window,Canvas& canvas,Equation* eq,QWidget* motif,QWidget* colors) {
    const QSize size(241,151);
    QJsonObject report{{"application",QCoreApplication::applicationFilePath()},
                       {"frame_size",QJsonArray{size.width(),size.height()}}};
    QJsonArray frames;
    auto require=[](bool ok,QString why){if(!ok)throw std::runtime_error(why.toStdString());};
    auto button=[](QWidget* panel,QString name) -> QPushButton* {
        for(auto b:panel->findChildren<QPushButton*>())
            if(b->text()==name||b->accessibleName()==name)return b;
        throw std::runtime_error(("Missing button: "+name).toStdString());
    };
    auto frame=[&](QString name) {
        QElapsedTimer t;t.start();
        QImage im;
        while(im.isNull()){
            QApplication::processEvents();
            im=canvas.result();
            require(t.elapsed()<30000,"Render timed out: "+name);
            if(im.isNull())QThread::msleep(2);
        }
        require(im.size()==size&&im.format()==QImage::Format_RGB32,"Wrong frame dimensions or format: "+name);
        const auto p=reinterpret_cast<const QRgb*>(im.constBits());
        require(std::any_of(p,p+im.width()*im.height(),[&](QRgb x){return x!=*p;}),"Uniform frame: "+name);
        auto digest=QCryptographicHash::hash(QByteArrayView(reinterpret_cast<const char*>(p),im.sizeInBytes()),
                                            QCryptographicHash::Sha256).toHex();
        frames.append(QJsonObject{{"name",name},{"sha256_rgb32",QString::fromLatin1(digest)}});
        return digest;
    };
    auto zoomCheck=[&](QString type){
        auto start=window.scene();
        auto original=frame(type+" original");
        for(int units:{240,-240}){
            const auto r=canvas.area();
            QPointF anchor=r.center()+QPointF(.07*r.width(),-.05*r.height());
            QWheelEvent e(anchor,canvas.mapToGlobal(anchor),{},QPoint(0,units),
                          Qt::NoButton,Qt::NoModifier,Qt::NoScrollPhase,false);
            QApplication::sendEvent(&canvas,&e);
            require(std::abs(widthRatio(canvas.v,start.view)-(units>0?.5:2.))<1e-12,"Wheel scale");
            require(frame(type+(units>0?" zoom in":" zoom out"))!=original,"Wheel image unchanged");
            canvas.undo();
            require(window.scene()==start && frame(type+" undo")==original,"Wheel undo mismatch");
        }
    };
    auto combo=[&](QWidget* panel,int count){
        auto box=panel->findChild<QComboBox*>();
        require(box&&box->count()==count,"Missing choices");
        return box;
    };
    try {
        window.install(Project{{preset(0),{},size},carpetHome(),{}},{});
        zoomCheck("Mandelbrot");
        report["formula_wheel_in_out_undo"]=true;
        auto formulasBox=combo(eq,int(formulas.size()));
        QSet<QByteArray> seen;
        for(int i=0;i<int(formulas.size());++i){
            formulasBox->activated(i);
            require(canvas.v.formula==formulas[i]&&!Canvas::cpu(canvas.v),"Formula switch");
            seen.insert(frame(formulasBox->itemText(i)));
        }
        require(int(seen.size())==int(formulas.size()),"Duplicate formula frames");
        report["gpu_formulas"]=int(seen.size());
        formulasBox->activated(1);
        auto julia=frame("Julia before edits");
        auto palettes=combo(colors,paletteCount);
        seen.clear();
        for(int i=0;i<paletteCount;++i){
            palettes->setCurrentIndex(i);
            seen.insert(frame(palettes->itemText(i)));
        }
        require(seen.size()==paletteCount,"Duplicate palette frames");
        report["palettes"]=int(seen.size());
        palettes->setCurrentIndex(0);
        auto shift=colors->findChild<QSlider*>();
        require(shift!=nullptr,"Palette slider missing");
        shift->setValue(21);
        require(paletteState(colors).colors.phase==21 && frame("shift")!=julia,"Palette shift");
        button(colors,"Сбросить")->click();
        require(frame("reset palette")==julia,"Palette reset");
        report["palette_shift_and_reset"]=true;

        // Use the editor's actual input validation and Apply action.
        auto open=button(eq,"Редактор…");
        QTimer editor;
        editor.setSingleShot(true);
        bool rejected=false;
        QString custom="z^2+k+0.025*conj(z)";
        QObject::connect(&editor,&QTimer::timeout,&window,[&]{
            auto d=qobject_cast<QDialog*>(QApplication::activeModalWidget());
            if(!d)return;
            auto inputs=d->findChildren<QLineEdit*>();
            for(auto b:d->findChildren<QPushButton*>())if(b->text()=="Применить"&&inputs.size()>=3){
                inputs[2]->setText("z+");rejected=!b->isEnabled();
                inputs[2]->setText(custom);
                if(b->isEnabled()){b->click();return;}
            }
            d->reject();
        });
        editor.start(20);open->click();editor.stop();
        require(rejected&&canvas.v.formula.step==custom.toStdString()&&Canvas::cpu(canvas.v),"Formula editor");
        auto edited=frame("custom formula");
        require(edited!=julia,"Formula edit unchanged");
        report["invalid_formula_blocked_and_custom_cpu_rendered"]=true;
        const View previous=canvas.v;

        button(&window,"Узоры")->click();
        require(canvas.v.carpet,"Pattern mode");
        zoomCheck("Pattern");
        report["pattern_wheel_in_out_undo"]=true;
        auto patterns=combo(motif,6);
        seen.clear();
        for(int i=0;i<6;++i){
            patterns->activated(i);
            seen.insert(frame(patterns->itemText(i)));
        }
        require(seen.size()==6,"Duplicate pattern frames");
        report["pattern_presets"]=int(seen.size());
        patterns->activated(0);
        auto base=frame("before pattern edits");
        button(motif,"Ряд 1, столбец 1")->click();
        auto first=frame("cut corner");
        require(canvas.v.pattern.holes==17 && first!=base,"Pattern edit");
        button(motif,"Поворот")->click();
        require(canvas.v.pattern.holes==20 && frame("rotate")!=first,"Pattern rotation");
        button(motif,"Отразить")->click();
        require(canvas.v.pattern.holes==17 && frame("reflect")==first,"Pattern reflection");
        report["pattern_edit_rotate_reflect"]=true;
        const View pattern=canvas.v;
        button(&window,"Формулы")->click();
        require(canvas.v==previous && frame("return to formula")==edited,"Lost formula view");
        button(&window,"Узоры")->click();
        require(canvas.v==pattern && frame("return to pattern")==first,"Lost pattern view");
        report["both_views_restored"]=true;
        report["passed"]=true;
    }catch(const std::exception& e){
        report["passed"]=false;report["error"]=QString::fromUtf8(e.what());
    }
    report["frames"]=frames;
    QDir dir("results/stage6");
    if(!dir.mkpath("."))return false;
    QSaveFile out(dir.filePath("modes.json"));
    auto data=QJsonDocument(report).toJson();
    return out.open(QIODevice::WriteOnly)&&out.write(data)==data.size()&&out.commit()&&report["passed"].toBool();
}

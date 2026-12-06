#include "color.h"
#include <QtWidgets>
#include <cmath>
#include <cstdio>
#undef NDEBUG
#include <cassert>
int main(int argc, char** argv){
    qputenv("QT_QPA_PLATFORM","offscreen");
    QApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
    QApplication app(argc,argv);
    QTimer::singleShot(15000,[]{qFatal("Timeout in palette test");});
    Colors current;
    std::unique_ptr<QWidget> p(palettePanel([&](Colors c){current=c;}));
    auto buttons=p->findChildren<QPushButton*>();
    auto button=[&](const QString& prefix){
        for(auto ptr:buttons)if(ptr->text().startsWith(prefix)||ptr->accessibleName()==prefix)return ptr;
        throw std::exception();
    };
    auto combo=p->findChild<QComboBox*>();
    assert(combo->count()==8);
    auto sliders=p->findChildren<QSlider*>();
    assert(sliders.size()==3);
    for(int i=0;i<8;++i) {
        combo->setCurrentIndex(i);
        assert(current.palette==i);
        for(int j=0;j<9;++j) assert(ramp(current,j/9.)==colorStop(current,j));
    }
    button("Настроить")->click();
    sliders[1]->setValue(4);sliders[0]->setValue(30);sliders[2]->setValue(0);
    button("Развернуть")->click();
    assert(current.saturation==0 && current.repeats==4 && current.phase==30 && current.reverse);
    QTimer::singleShot(20,[&]{
        QDialog* d=qobject_cast<QDialog*>(app.activeModalWidget());
        assert(d);
        for(auto line:d->findChildren<QLineEdit*>())if(line->accessibleName()=="HEX"){
            line->setText("abcd01");emit line->textEdited("abcd01");
            assert(d->findChildren<QSpinBox*>()[2]->value()==1);
        }
        d->accept();
    });
    button("Цвет 5")->click();
    assert(colorStop(current,4)==0xffabcd01);
    combo->setCurrentIndex(1);combo->setCurrentIndex(7);
    assert(colorStop(current,4)==0xffabcd01);
    QTemporaryDir dir("palette-test-XXXXXX");
    assert(dir.isValid());
    auto path=QFileInfo(dir.filePath("градиент.json")).absoluteFilePath();
    auto chooseFile=[&](bool save,bool expectError=false){
        bool reported=false;
        QTimer watch;
        QObject::connect(&watch,&QTimer::timeout,&watch,[&]{
            auto message=qobject_cast<QMessageBox*>(app.activeModalWidget());
            if(message){reported=true;message->accept();}
        });
        watch.start(30);
        QTimer::singleShot(50,[&]{
            auto dialog=qobject_cast<QFileDialog*>(app.activeModalWidget());
            assert(dialog);
            dialog->setDirectory(QFileInfo(path).absolutePath());
            dialog->selectFile(path);
            auto input=dialog->findChild<QLineEdit*>("fileNameEdit");
            if(input)input->setText(QFileInfo(path).fileName());
            static_cast<QDialog*>(dialog)->accept();
        });
        button(save?"Сохранить":"Открыть")->click();
        assert(reported==expectError);
    };
    const Colors edited=current;
    chooseFile(true);
    assert(QFileInfo(path).exists());
    button("Сбросить")->click();
    combo->setCurrentIndex(2);
    chooseFile(false);
    assert(current==edited && combo->currentText().endsWith('*'));
    QFile f(path);
    assert(f.open(QIODevice::ReadOnly));
    QJsonObject original=QJsonDocument::fromJson(f.readAll()).object();
    f.close();
    auto checkBad=[&](QByteArray contents){
        assert(f.open(QIODevice::WriteOnly));
        assert(f.write(contents)==contents.size());
        f.close();
        chooseFile(false,true);
        assert(current==edited);
    };
    checkBad("{");
    checkBad(QByteArray(16385,' ')+QJsonDocument(original).toJson());
    auto stops=original.value("colors").toArray();stops[4]="#ffgg00";
    const QJsonObject invalid{{"version",2},{"format","other"},{"palette",8},{"phase",-1},
        {"saturation",151},{"repeats",1.5},{"reverse","false"},{"colors",stops}};
    for(auto i=invalid.constBegin();i!=invalid.constEnd();++i){
        QJsonObject bad=original;bad[i.key()]=i.value();
        checkBad(QJsonDocument(bad).toJson());
    }
    button("Сбросить")->click();
    assert(current==Colors{7});
    Frame frame;
    for(int i=0;i<2048;++i)frame.pixels.push_back({1,i/2047.f});
    auto r=rangeOf(frame);
    auto m=colorize(frame,64,32,current,false,&r);
    auto s=colorize(frame,64,32,current,true);
    auto b=colorize(frame,64,32,Colors{},true);
    assert(m!=s && b!=s);
    auto words=reinterpret_cast<const QRgb*>(s.constBits());
    assert(words[0]==words[2047]);
    for(int i=0;i<2048;++i)assert(qGray(words[i])==qGreen(words[i]));
    puts("All checks passed.");
}

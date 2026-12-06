// This observer is linked only in the temporary documentation build.
#pragma once
#include "workspace.h"
#include "equation.h"
#include "study.h"
#include "replay.h"
#include "exportui.h"
#include <iostream>

namespace capture_helpers {
void fail(const char* reason){
    std::cerr<<reason<<std::endl;
    std::exit(1);
}
void settle(){
    for(int j=0;j<6;++j)QApplication::processEvents();
}
void shot(QWidget* widget,const char* file){
    if(auto focus=widget->focusWidget())focus->clearFocus();
    settle();
    // Transparent child panes inherit the dark background from the whole rail.
    auto backdrop=widget;
    while(!backdrop->isWindow() && backdrop->objectName()!="rail")
        backdrop=backdrop->parentWidget();
    auto pixels=backdrop->grab(QRect(widget->mapTo(backdrop,QPoint()),widget->size()));
    QString path=QString("manual/images/%1.png").arg(file);
    if(!pixels.save(path))fail("Cannot save PNG");
    std::cout<<file<<" "<<pixels.width()<<" x "<<pixels.height()<<std::endl;
}
QPushButton* control(QWidget* w,QString name){
    for(auto b:w->findChildren<QPushButton*>())
        if(b->text().startsWith(name)||b->accessibleName()==name)return b;
    fail(("Missing control "+name).toUtf8().constData());return nullptr;
}
void observeDialog(std::function<void(QDialog*)> fn){
    QTimer::singleShot(40,[fn]{
        auto d=qobject_cast<QDialog*>(QApplication::activeModalWidget());
        if(!d)fail("Missing dialog");
        fn(d);
    });
}
}

int capture(Workspace& w,Canvas& c,Equation* eq,QWidget* pattern,QWidget* colors,
            QPushButton* files,QPushButton* marks){
    using namespace capture_helpers;
    auto frame=[&](const char* name) {
        settle();
        QElapsedTimer time;time.start();
        while(c.result().isNull()){
            if(time.elapsed()>60000)fail("Frame not ready");
            QApplication::processEvents();QThread::msleep(3);
        }
        if(name)shot(&w,name);
    };
    auto menu=[](QMenu* m,const char* name){
        m->popup({0,0});m->setActiveAction(nullptr);shot(m,name);m->hide();
    };
    auto modal=[](const char* name){
        observeDialog([name](QDialog* d){shot(d,name);d->reject();});
    };

    QFontDatabase::addApplicationFallbackFontFamily(QChar::Script_Common,"Segoe UI Symbol");
    w.resize(1144,660);
    w.install(gallery(),{});
    frame("main");
    menu(files->menu(),"project");
    menu(marks->menu(),"bookmarks");
    modal("manage");
    marks->menu()->actions().at(1)->trigger();
    ExportOptions exportSettings;
    exportSettings.limit=c.v.limit;
    exportSettings.samples=2;
    modal("export");exportDialog(&w,w.scene(),c.result(),exportSettings);
    exportSettings.jpeg=true;
    modal("jpeg");exportDialog(&w,w.scene(),c.result(),exportSettings);
    control(colors,"Настроить")->click();
    shot(colors,"colors");
    modal("picker");control(colors,"Цвет 5")->click();
    control(colors,"Свернуть")->click();

    w.jump(3);frame("custom");
    modal("equation");control(eq,"Редактор")->click();
    w.jump(2);frame("pattern");shot(pattern,"grid");

    w.install(Project{{preset(1),{},{}},carpetHome(),{}},{});
    frame("spiral");
    c.select(preset(2));frame("deep");
    c.home(formulas[1]);frame("julia");
    c.mode(true);frame("carpet");
    c.mode(false);c.home(formulas[0]);frame("overview");
    observeDialog([](QDialog* study){
        study->resize(1008,660);
        observeDialog([](QDialog* coords){
            auto fields=coords->findChildren<QLineEdit*>();
            fields.at(0)->setText("0");
            fields.at(1)->setText("1");
            fields.at(2)->setText("32");
            shot(coords,"coords");
            control(coords,"Рассчитать")->click();
        });
        control(study,"Задать точку")->click();
        study->findChild<QSlider*>()->setValue(2);
        shot(study,"study");
        auto tabs=study->findChild<QTabWidget*>();
        tabs->setCurrentIndex(2);
        tabs->currentWidget()->findChild<QComboBox*>()->setCurrentIndex(3);
        control(tabs->currentWidget(),"Подсказка")->click();
        shot(study,"lessons");
        study->reject();
    });
    study(c);
    return 0;
}

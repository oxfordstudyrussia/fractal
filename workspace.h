#pragma once
#include "project.h"
#include "canvas.h"

class Workspace : public QWidget {
    Canvas* canvas;
    QWidget* palette;
    QPushButton* marks;
    std::vector<Bookmark> bookmarks;
    QString path;
    std::optional<Project> saved;
    bool changed=false;
    void warning(QString error) {
        QMessageBox box(QMessageBox::Warning,"Орбита",error,QMessageBox::Ok,this);
        box.setTextFormat(Qt::PlainText); box.exec();
    }
    void title() {
        QString name=path.isEmpty()? "Новый проект" : QFileInfo(path).completeBaseName();
        setWindowTitle("Орбита — "+name+(changed?"  •":""));
        if(marks)marks->setText(QString("☆ Закладки (%1)   ▾").arg(bookmarks.size()));
    }
    bool save(bool as) {
        QString file=path;
        if(as||file.isEmpty()) {
            QFileDialog dlg(this,"Сохранить проект");
            dlg.setAcceptMode(QFileDialog::AcceptSave);
            dlg.setNameFilter("Проекты Орбиты (*.orbita)");dlg.setDefaultSuffix("orbita");
            dlg.selectFile(file.isEmpty()?"Мой фрактал.orbita":file);
            if(dlg.exec()!=QDialog::Accepted)return false;
            file=dlg.selectedFiles().first();
        }
        QString error=write(file);
        if(!error.isEmpty()){warning(error);return false;}
        return true;
    }
    bool mayLeave() {
        if(!changed || (saved && snapshot()==*saved))return true;
        QMessageBox box(QMessageBox::Question,"Орбита","Сохранить изменения проекта?",QMessageBox::NoButton,this);
        auto yes=box.addButton("Сохранить",QMessageBox::AcceptRole);
        auto no=box.addButton("Не сохранять",QMessageBox::DestructiveRole);
        box.addButton("Отмена",QMessageBox::RejectRole);
        box.setDefaultButton(yes);box.exec();
        return box.clickedButton()==no || (box.clickedButton()==yes&&save(false));
    }
    QString askName(int edit=-1) {
        if(edit<0&&bookmarks.size()>=128){warning("В одном проекте можно хранить до 128 закладок.");return {};}
        auto unique=[&](QString name){
            for(int i=0;i<int(bookmarks.size());++i)
                if(i!=edit && bookmarks[i].name==name)return false;
            return true;
        };
        QInputDialog dlg(this);dlg.setWindowTitle(edit<0?"Добавить закладку":"Переименовать закладку");
        dlg.setLabelText("Имя закладки");
        QString stem=canvas->v.carpet?"Узор":QString::fromStdString(canvas->v.formula.name).left(56);
        QString name=edit<0?stem:bookmarks[edit].name;
        for(int i=2;!unique(name);++i)name=stem+" "+QString::number(i);
        dlg.setTextValue(name);dlg.setOkButtonText("Готово");dlg.setCancelButtonText("Отмена");
        while(dlg.exec()==QDialog::Accepted) {
            name=dlg.textValue().trimmed();
            if(!name.isEmpty()&&name.size()<=64&&unique(name)&&
               std::none_of(name.begin(),name.end(),[](QChar c){return c.category()==QChar::Other_Control;}))return name;
            warning("Укажите уникальное имя длиной от 1 до 64 символов.");
        }
        return {};
    }
    void add() {
        QString name=askName();
        if(!name.isEmpty()){bookmarks.push_back({name,scene()});touch();}
    }
    void editBookmarks() {
        QDialog dialog(this);dialog.setWindowTitle("Закладки проекта");dialog.resize(470,340);
        auto box=new QVBoxLayout(&dialog);
        auto list=new QListWidget;box->addWidget(list);
        for(auto& bm:bookmarks)list->addItem(bm.name);
        list->setCurrentRow(0);
        auto row=new QHBoxLayout;box->addLayout(row);
        auto act=[&](QString name,auto fn){
            auto button=new QPushButton(name);row->addWidget(button);
            connect(button,&QPushButton::clicked,&dialog,fn);
        };
        auto go=[&]{if(list->currentRow()>=0){jump(list->currentRow());dialog.accept();}};
        connect(list,&QListWidget::itemDoubleClicked,&dialog,go);
        act("Открыть",go);
        act("Переименовать",[&]{
            int i=list->currentRow();if(i<0)return;
            auto name=askName(i);
            if(!name.isEmpty()){list->item(i)->setText(name);bookmarks[i].name=name;touch();}
        });
        act("Удалить",[&]{
            int i=list->currentRow();if(i<0)return;
            QMessageBox confirm(QMessageBox::Question,"Закладки","Удалить выбранную закладку?",QMessageBox::NoButton,&dialog);
            auto yes=confirm.addButton("Удалить",QMessageBox::DestructiveRole);
            confirm.setDefaultButton(confirm.addButton("Отмена",QMessageBox::RejectRole));
            confirm.exec();if(confirm.clickedButton()!=yes)return;
            delete list->takeItem(i);bookmarks.erase(bookmarks.begin()+i);touch();
            if(bookmarks.empty())dialog.accept();
        });
        act("Готово",[&]{dialog.accept();});dialog.exec();
    }
    void closeEvent(QCloseEvent* event) override {if(!mayLeave())event->ignore();}
public:
    void bind(Canvas* c,QWidget* pal,QPushButton* files,QPushButton* bm) {
        canvas=c;palette=pal;marks=bm;
        canvas->restoredPalette=[this](const PaletteState& p){showPalette(palette,p);};
        auto menu=new QMenu(this);files->setMenu(menu);
        auto action=[&](QString name,QString hotkey,auto fn) {
            auto a=menu->addAction(name);a->setShortcut(QKeySequence(hotkey));addAction(a);
            connect(a,&QAction::triggered,this,fn);
        };
        action("Новый проект","Ctrl+N",[this]{
            if(!mayLeave())return;
            Project blank{{preset(1),{},{}},carpetHome(),{}};
            install(blank,"");
        });
        action("Открыть…","Ctrl+O",[this]{
            if(!mayLeave())return;
            auto name=QFileDialog::getOpenFileName(this,"Открыть проект",path,"Проекты Орбиты (*.orbita);;Все файлы (*)");
            if(!name.isEmpty())open(name);
        });
        menu->addSeparator();
        action("Сохранить","Ctrl+S",[this]{save(false);});
        action("Сохранить как…","Ctrl+Shift+S",[this]{save(true);});
        auto markMenu=new QMenu(this);marks->setMenu(markMenu);
        new QShortcut(QKeySequence("Ctrl+D"),this,[this]{add();});
        connect(markMenu,&QMenu::aboutToShow,this,[=,this] {
            markMenu->clear();
            markMenu->addAction("Добавить текущий кадр…\tCtrl+D",this,[this]{add();});
            if(bookmarks.empty())return;
            markMenu->addAction("Управление закладками…",this,[this]{editBookmarks();});
            markMenu->addSeparator();
            auto current=scene();
            for(size_t i=0;i<bookmarks.size();++i) {
                auto name=bookmarks[i].name;name.replace("&","&&");
                auto a=markMenu->addAction(name,this,[=,this]{jump(i);});
                a->setCheckable(true);a->setChecked(current==bookmarks[i].scene);
            }
        });
        title();
    }
    Scene scene() const {return {canvas->v,paletteState(palette),canvas->pixels()};}
    QString projectPath() const {return path;}
    Project snapshot() const {return {scene(),canvas->other(),bookmarks};}
    void touch() {
        if(!saved)return;
        auto here=scene();
        // Resizing an untitled window alone should not trigger a save prompt.
        if(path.isEmpty()&&!canvas->pinned())here.pixels=saved->current.pixels;
        changed=here!=saved->current || canvas->other()!=saved->other || bookmarks!=saved->bookmarks;
        title();
    }
    void clean(QString file={}) {
        path=file;saved=snapshot();changed=false;title();
    }
    void jump(size_t i) {
        const auto& s=bookmarks.at(i).scene;
        canvas->restore(s.view,s.pixels,s.palette,nullptr,paletteState(palette));
    }
    QString write(QString file) {
        auto error=saveProject(file,snapshot());
        if(error.isEmpty())clean(file);
        return error;
    }
    void install(const Project& p,QString file) {
        bookmarks=p.bookmarks;
        canvas->restore(p.current.view,p.current.pixels,p.current.palette,&p.other,{});
        clean(file);
    }
    void example(const Project& p) {if(mayLeave())install(p,{});}
    QString read(QString file) {
        Project p;auto err=loadProject(file,p);
        if(err.isEmpty())install(p,file);
        return err;
    }
    void open(const QString& file) {
        auto err=read(file);if(!err.isEmpty())warning(err);
    }
};

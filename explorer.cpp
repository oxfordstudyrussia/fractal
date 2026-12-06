#include "workspace.h"
#include "exportaction.h"
#include "equation.h"
#include "pattern.h"
#include "replay.h"
#include "motion.h"
#include "study.h"
#include "modecheck.h"

static QString magnification(const View& v) {
    auto e=v.width.find('e');
    int shift=e==std::string::npos ? 0 : -std::stoi(v.width.substr(e+1));
    double m=5/std::stod(v.width.substr(0,e));
    int exp=int(std::floor(std::log10(m)));
    double digits=m/std::pow(10.,exp);
    exp+=shift;
    if (exp>=-3 && exp<6) return "× "+QLocale(QLocale::Russian).toString(digits*std::pow(10.,exp),'g',6);
    if(digits>=9.9995) {digits=1; ++exp;}
    QString power=exp<0?QString("⁻"):QString();
    for(auto c:QString::number(std::abs(exp))) power+=QString("⁰¹²³⁴⁵⁶⁷⁸⁹")[c.digitValue()];
    QString a=QString::number(digits,'g',4).replace('.',',');
    return (a=="1"?QString("× 10"):a+" × 10")+power;
}
static QIcon logo() {
    QPixmap icon(96,96); icon.fill(Qt::transparent);
    QPainter p(&icon); p.setRenderHint(QPainter::Antialiasing);
    p.translate(48,48);
    p.setPen(QPen(QColor("#85d6ff"),5));
    for(int i=0;i<3;++i) {p.drawEllipse(QRectF(-42,-19,84,38));p.rotate(60);}
    p.setPen(Qt::NoPen);p.setBrush(QColor("#ffb365"));p.drawEllipse(QPoint(0,0),9,9);
    p.end();return QIcon(icon);
}
int explore(Gpu& gpu) {
    QApplication::setStyle("Fusion");
    Workspace window;
    window.setWindowTitle("Орбита — исследование фракталов");
    window.setWindowIcon(logo());
    window.setStyleSheet(R"(
        QWidget {color:#eef3ff; font:15px "Segoe UI";}
        QWidget#root, QDialog, QMessageBox {background:#101525;}
        QComboBox, QLineEdit, QListWidget {
            background:#1a2237; border:1px solid #394765; border-radius:6px;
            padding:5px 7px; selection-background-color:#30537b; color:#eef3ff;
        }
        QLineEdit:focus, QComboBox:hover {border-color:#7dd9ff;}
        QMenu, QComboBox QAbstractItemView {
            background:#182138; border:1px solid #394765; color:#eef3ff;
            selection-background-color:#335375; selection-color:white;
        }
        QMenu {padding:6px;}
        QMenu::item {padding:7px 24px; border-radius:5px;}
        QMenu::item:selected {background:#335375;}
        QMenu::separator {background:#394765; height:1px; margin:5px 8px;}
        QPushButton::menu-indicator {image:none;}
        QLabel#minor {color:#b0bfdc; font-size:13px;}
        QLabel#title {font-size:21px; font-weight:600;}
        QLabel#section {font-size:16px; font-weight:600;}
        QLabel#accent {color:#86e5df; font-size:14px;}
        QLabel#zoom {color:#9adeff; font-size:19px; font-weight:600;}
        QLabel#coords {font:14px Consolas; color:#bac7e1;}
        QPushButton {background:#1a2237; border:1px solid #303c58; border-radius:8px;
                     font-size:14px; padding:0 11px; min-height:34px;}
        QPushButton#card {text-align:left; padding:0 7px; font-weight:600;}
        QPushButton:checked {background:#213a5a; border:1px solid #7dd9ff;}
        QPushButton:hover {background:#304363; border-color:#7dd9ff;}
        QPushButton:disabled {color:#7784a1; border-color:#232d44;}
        QPushButton:pressed {background:#406894;}
        QSlider::groove:horizontal {height:5px; background:#36435e; border-radius:2px;}
        QSlider::sub-page:horizontal {background:#7ed9ff; border-radius:2px;}
        QSlider::handle:horizontal {background:#ecfaff; width:15px; margin:-5px 0; border-radius:7px;}
        QToolTip {color:#eef3ff; background:#213253; padding:4px;}
        QScrollArea, QWidget#rail {background:#131a2c; border:none;}
    )");
    window.setObjectName("root");
    auto *layout=new QVBoxLayout(&window); layout->setSpacing(0);layout->setContentsMargins(0,0,0,0);
    auto label=[](QBoxLayout *row,QString name,QString text) {
        auto l=new QLabel(text);l->setObjectName(name);row->addWidget(l);return l;
    };
    auto button=[](QBoxLayout *row,QString text,auto action) {
        auto b=new QPushButton(text);row->addWidget(b);b->setCursor(Qt::PointingHandCursor);
        QObject::connect(b,&QPushButton::clicked,b,action);return b;
    };
    auto bar=[&](int margin) {
        auto r=new QHBoxLayout;layout->addLayout(r);r->setContentsMargins(18,margin,18,margin);
        r->setSpacing(10);return r;
    };
    auto canvas=new Canvas(gpu);
    auto header=bar(12);
    label(header,"","")->setPixmap(window.windowIcon().pixmap(34,34));
    label(header,"title","Орбита");
    auto files=button(header,"Проект   ▾",[]{});
    auto marks=button(header,"Закладки   ▾",[]{});
    auto learn=button(header,"Обучение",[=]{study(*canvas);});
    learn->setToolTip("Орбита точки, разбор формулы и задания  ·  F1");
    learn->setShortcut(QKeySequence(Qt::Key_F1));
    canvas->inspectPoint=[=](QPointF p){study(*canvas,p);};
    new QShortcut(QKeySequence(Qt::Key_Escape),&window,[=]{canvas->pause();});
    header->addStretch();
    auto back=button(header,"←   Назад",[=]{canvas->undo();});back->setShortcut(QKeySequence::Undo);
    back->setToolTip("Вернуть предыдущий вид  ·  Ctrl+Z");
    auto home=button(header,"Обзор",[=]{canvas->home();});
    // Changing a button's text also changes its mnemonic and clears its shortcut.
    new QShortcut(QKeySequence(Qt::Key_Home), &window, [=]{canvas->home();});
    home->setToolTip("Начальный вид выбранного фрактала  ·  Home");
    button(header,"−",[=]{canvas->step(-1);})->setShortcut(QKeySequence("-"));
    auto scale=label(header,"zoom","");scale->setMinimumWidth(130);scale->setAlignment(Qt::AlignCenter);
    button(header,"+",[=]{canvas->step(1);})->setShortcut(QKeySequence("+"));
    header->addStretch();
    label(header,"accent","●   "+QString::fromStdString(gpu.name()).remove("NVIDIA GeForce "));
    ExportOptions lastExport;
    auto saveImage=button(header,"Экспорт…",[&]{startExport(window,*canvas,gpu,lastExport);});
    saveImage->setToolTip("Экспорт кадра в PNG или JPEG  ·  Ctrl+E");
    saveImage->setStyleSheet("QPushButton{background:#8acff9;color:#0a172d;font-weight:600;"
                             "border-color:#8acff9;padding:0 15px;}QPushButton:hover{background:#b2e2ff;}");
    auto body=new QHBoxLayout;body->setSpacing(0);layout->addLayout(body,1);body->addWidget(canvas,1);
    auto scroll=new QScrollArea;scroll->setWidgetResizable(true);scroll->setFixedWidth(310);
    auto rail=new QWidget;rail->setObjectName("rail");scroll->setWidget(rail);body->addWidget(scroll);
    auto panel=new QVBoxLayout(rail);panel->setContentsMargins(18,18,18,18);panel->setSpacing(7);
    auto tabs=new QHBoxLayout;panel->addLayout(tabs);panel->addSpacing(6);
    auto mandel=button(tabs,"Формулы",[=]{canvas->mode(false);});
    auto carpet=button(tabs,"Узоры",[=]{canvas->mode(true);});
    auto modes=new QButtonGroup(&window);
    for(auto b:{mandel,carpet}){b->setCheckable(true);modes->addButton(b);}
    mandel->setToolTip("Мандельброт, Жюлиа и собственные формулы");
    carpet->setToolTip("Узор на всех масштабах  ·  редактор сетки");
    auto mandelBox=new QWidget;panel->addWidget(mandelBox);
    auto basic=new QVBoxLayout(mandelBox);basic->setContentsMargins(0,0,0,0);basic->setSpacing(6);
    auto eq=new Equation(canvas);basic->addWidget(eq);
    const QString names[3]={"Общий вид","Спирали","Снежинка"};
    std::vector<QPushButton*> cards;
    for (int i=0;i<3;++i) {
        auto b=button(basic,"   "+names[i]+"   "+magnification(preset(i)),[=]{if(i==0)canvas->home();else {auto p=preset(i);p.formula=canvas->v.formula;canvas->select(p);}});
        b->setCheckable(true); b->setObjectName("card"); b->setFixedHeight(42);
        b->setIcon(QIcon(QApplication::applicationDirPath()+"/assets/"+QString::number(i)+".png"));
        b->setIconSize({60,34});
        cards.push_back(b);
    }
    basic->addSpacing(6);auto row=new QHBoxLayout;basic->addLayout(row);
    label(row,"section","Лимит итераций");row->addStretch();
    auto limit=label(row,"accent","");
    auto slider=new QSlider(Qt::Horizontal);slider->setRange(1,32);slider->setFixedHeight(24);
    slider->setToolTip("Чем выше лимит, тем больше деталей можно увидеть на границе.");
    basic->addWidget(slider);
    QObject::connect(slider,&QSlider::valueChanged,canvas,[=](int n){canvas->iterations(128*n);});
    label(basic,"minor","Тёмные точки не достигли условия остановки за заданное число шагов.")->setWordWrap(true);
    auto pattern=new QWidget;panel->addWidget(pattern);
    auto lesson=new QVBoxLayout(pattern);lesson->setContentsMargins(0,0,0,0);lesson->setSpacing(10);
    auto motif=patternPanel([=](Pattern p){auto next=canvas->v;next.pattern=p;canvas->select(next);});
    lesson->addWidget(motif);
    auto steps=new QHBoxLayout;lesson->addLayout(steps);
    auto smaller=button(steps,"",[=]{canvas->step(-1,canvas->v.pattern.side);});
    auto larger=button(steps,"",[=]{canvas->step(1,canvas->v.pattern.side);});
    panel->addSpacing(12);
    auto colors=palettePanel([=,&window](Colors c){canvas->palette(c);window.touch();});
    panel->addWidget(colors);
    window.bind(canvas,colors,files,marks);
    files->menu()->addSeparator();
    files->menu()->addAction("Галерея примеров",&window,[&]{window.example(gallery());});
    auto openGuide=[&window](bool pdf){
        const QString path=QCoreApplication::applicationDirPath()+(pdf?"/Guide.pdf":"/Guide.txt");
        QFileInfo file(path);
        QString message;
        if(!file.isFile() || !file.isReadable())
            message="Файл справки недоступен. Проверьте содержимое папки приложения или повторите установку.";
        else if(!QDesktopServices::openUrl(QUrl::fromLocalFile(path)))
            message=pdf?"Windows не удалось открыть PDF. Попробуйте открыть файл в браузере или программе для чтения PDF.":
                        "Windows не удалось открыть текстовый файл. Попробуйте открыть его в Блокноте.";
        else return;
        if(pdf)message+="\n\nВ меню «Проект» доступна «Краткая справка (TXT)».";
        QMessageBox box(QMessageBox::Warning,"Справка Орбиты",message,QMessageBox::Ok,&window);
        box.setTextFormat(Qt::PlainText);
        box.setInformativeText(QDir::toNativeSeparators(path));
        box.exec();
    };
    auto manual=files->menu()->addAction("Руководство пользователя (PDF)",&window,[openGuide]{openGuide(true);});
    manual->setShortcut(QKeySequence("Ctrl+F1"));window.addAction(manual);
    files->menu()->addAction("Краткая справка (TXT)",&window,[openGuide]{openGuide(false);});
    files->menu()->addSeparator();
    auto exportAction=files->menu()->addAction("Экспорт изображения…");
    exportAction->setShortcut(QKeySequence("Ctrl+E"));window.addAction(exportAction);
    QObject::connect(exportAction,&QAction::triggered,saveImage,&QPushButton::click);
    panel->addStretch(1);
    panel->addSpacing(8);
    label(panel,"section","Центр кадра");
    auto coords=label(panel,"coords","");
    auto copy=button(panel,"Скопировать координаты",[=] {
        const auto& v=canvas->v;
        QApplication::clipboard()->setText(QString::fromStdString(
            std::string(v.carpet?"Узор":v.formula.name)+"\nRe = "+v.re+"\nIm = "+v.im+"\nwidth = "+v.width+(v.carpet?"":"\nlimit = "+std::to_string(v.limit))));
        QToolTip::showText(QCursor::pos(),"Координаты и масштаб скопированы",canvas);
    });
    copy->setToolTip("Координаты без сокращений, ширина кадра и лимит итераций");
    auto footer=bar(9);
    auto fit=button(footer,"По окну",[=]{canvas->fitWindow();});
    fit->setToolTip("Изменить размеры сохранённого кадра по размеру окна");
    fit->setStyleSheet("min-height:24px;color:#9adeff;");
    auto note=label(footer,"minor","Колесо — масштаб    •    Перетаскивание — сдвиг");
    note->setMinimumHeight(26);
    footer->addStretch();auto info=label(footer,"accent","");
    info->setToolTip("GPU — вычисления на видеокарте для полного кадра.\nКадр — от последнего изменения вида до готовности цветного изображения.");
    canvas->status=[=](QString s){info->setText(s);};
    canvas->changed=[=,&window](bool hasHistory){
        auto v=canvas->v;
        note->setText(v.carpet?"Колесо — масштаб    •    Перетаскивание — сдвиг":
                               "Колесо — масштаб    •    Правая кнопка — орбита точки");
        fit->setVisible(canvas->pinned());
        if(!v.carpet) eq->sync(v.formula);
        else {
            showPattern(motif,v.pattern);
            smaller->setText(QString("÷%1  Отдалить").arg(v.pattern.side));
            larger->setText(QString("×%1  Приблизить").arg(v.pattern.side));
        }
        window.touch();
        mandelBox->setVisible(!v.carpet);
        pattern->setVisible(v.carpet);
        (v.carpet?carpet:mandel)->setChecked(true);
        home->setText(v.carpet?"К началу":"Обзор");
        scale->setText(magnification(v));
        back->setEnabled(hasHistory);
        limit->setText(QString::number(v.limit));
        QSignalBlocker lock(slider);
        slider->setValue(v.limit/128);
        for(int i=0;i<3;++i) {
            auto p=preset(i);p.limit=v.limit;p.formula=v.formula;cards[i]->setChecked(v==p);cards[i]->setVisible(mandelbrot(v.formula));
        }
        auto shortNum=[](const std::string& s) {
            auto q=QString::fromStdString(s);
            if(q.size()<=21) return q;
            int e=q.indexOf('e');
            return e>0 ? q.left(14)+"…"+q.mid(e) : q.left(20)+"…";
        };
        coords->setText("Re  "+shortNum(v.re)+"\nIm  "+shortNum(v.im));
    };
    canvas->changed(false);
    window.setMinimumSize(960,540);
    auto available=QGuiApplication::primaryScreen()->availableGeometry().size();
    window.resize(QSize(1460,870).boundedTo(available-QSize(64,72)));
    if(QCoreApplication::arguments().contains("--motion-test")) {
        MotionTest test(canvas,[=](View v){canvas->select(v);},[=]{return canvas->v;},
                        [=]{canvas->undo();},QString::fromStdString(gpu.name()));
        canvas->painted=[&](const View& v,bool full,int id,double cover){test.painted(v,full,id,cover);};
        window.showMaximized();test.start();
        int code=QApplication::exec();
        canvas->painted={};
        return code;
    }
    if(QCoreApplication::arguments().contains("--carpet")) canvas->v=carpetHome();
    window.show();
    window.clean();
    const auto args=QCoreApplication::arguments();
    if(args.contains("--modes-test"))return checkModes(window,*canvas,eq,motif,colors)?0:1;
    if(args.contains("--study-ui-test"))return studyTest(*canvas)?0:1;
    if(args.contains("--write-test")||args.contains("--read-test"))
        return replay(window,*canvas,args.contains("--write-test"));
    if(args.size()>1 && args.last().endsWith(".orbita",Qt::CaseInsensitive))
        window.open(args.last());
    return QApplication::exec();
}

#include "study.h"
#include "canvas.h"
#include "trace.h"
#include "lessons.h"
#include <mpfr.h>

namespace {
QString q(const std::string& s){return QString::fromStdString(s);}
QString compact(const std::string& s, int digits=14) {
    mpfr_t x;mpfr_init2(x,800);mpfr_set_str(x,s.c_str(),10,MPFR_RNDN);
    char text[96]{};
    mpfr_snprintf(text,sizeof text,"%.*Rg",digits,x);
    mpfr_clear(x);
    return QString::fromLatin1(text);
}
QPoint pixelAt(QPointF pos,QRectF area,QSize s) {
    return {std::clamp(int((pos.x()-area.left())*s.width()/area.width()),0,s.width()-1),
            std::clamp(int((pos.y()-area.top())*s.height()/area.height()),0,s.height()-1)};
}
const QColor ink("#0a1120"), warm("#ffb76b"), mint("#70dfd0");
void dot(QPainter& p,QPointF pos,QColor color){
    p.setPen(QPen(ink,2));p.setBrush(color);p.drawEllipse(pos,6,6);
    p.setPen(QPen(color,1.4));p.setBrush(Qt::NoBrush);p.drawEllipse(pos,10,10);
}

class Map : public QWidget {
    QRectF fit() const {
        auto s=QSizeF(image.size()).scaled(size(),Qt::KeepAspectRatio);
        return {(width()-s.width())/2,(height()-s.height())/2,s.width(),s.height()};
    }
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);p.fillRect(rect(),ink);
        if(image.isNull()){
            p.setPen(Qt::white);p.drawText(rect(),Qt::AlignCenter,
                "Для выбора мышью нужен полный кадр.\nКоординаты можно ввести вручную.");
            return;
        }
        p.setRenderHint(QPainter::SmoothPixmapTransform);
        auto r=fit();p.drawImage(r,image);
        if(selected) {
            p.setRenderHint(QPainter::Antialiasing);
            dot(p,r.topLeft()+QPointF((selected->x()+.5)*r.width()/image.width(),
                                       (selected->y()+.5)*r.height()/image.height()),warm);
        }
    }
    void mousePressEvent(QMouseEvent* e) override {
        if(e->button()==Qt::LeftButton&&!image.isNull()&&fit().contains(e->position()))
            pick(pixelAt(e->position(),fit(),image.size()));
    }
public:
    QImage image;
    std::optional<QPoint> selected;
    std::function<void(QPoint)> pick;
};

class Plane : public QWidget {
    QVector<QPointF> zs;
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);p.setRenderHint(QPainter::Antialiasing);
        p.fillRect(rect(),ink);
        QPointF o(width()/2.,height()/2.);
        auto message=[&](QString t){
            p.setPen(warm);p.drawText(rect().adjusted(20,0,-20,0),Qt::AlignCenter|Qt::TextWordWrap,t);
        };
        if(zs.isEmpty()){message("Начальное значение не определено");return;}
        int end=all?int(zs.size())-1:index;
        double ex=0,ey=0;
        for(int j=0;j<=end;++j){
            ex=std::max(ex,std::abs(zs[j].x()));ey=std::max(ey,std::abs(zs[j].y()));
        }
        if(std::max(ex,ey)>1e290){
            message("Значение слишком велико для графика. Числа доступны на вкладке «Шаги».");return;
        }
        double unit=std::max(ex/std::max(25.,o.x()-72),ey/std::max(25.,o.y()-46));
        if(unit<1e-290)unit=1./o.y();
        double power=std::pow(10.,std::floor(std::log10(unit*76)));
        double step=power;
        for(auto v:{1,2,5,10})if(v*power>=unit*60){step=v*power;break;}
        double cell=step/unit;
        auto at=[&](int i){return o+QPointF(zs[i].x()/unit,-zs[i].y()/unit);};
        QFont f("Segoe UI");f.setPixelSize(12);p.setFont(f);
        for(int j=-int(std::max(o.x(),o.y())/cell);j<=int(std::max(o.x(),o.y())/cell);++j) {
            p.setPen(QPen(QColor(j?"#1e2b42":"#526782"),1));
            double x=o.x()+cell*j,y=o.y()-cell*j;
            p.drawLine(QPointF(x,0),QPointF(x,height()));
            p.drawLine(QPointF(0,y),QPointF(width(),y));
            p.setPen(QColor("#a3b6ce"));
            auto t=QString::number(j*step,'g',4);
            if(x>=26&&x<width()-50)
                p.drawText(QRectF(x-30+(j?0:-12),o.y()+5,60,18),Qt::AlignCenter,t);
            if(j&&y>28&&y<height()-14)
                p.drawText(QRectF(o.x()-72,y-10,65,20),Qt::AlignRight|Qt::AlignVCenter,t);
        }
        p.setPen(mint);
        p.drawText(QPointF(width()-28,o.y()-8),"Re");
        p.drawText(QPointF(o.x()+9,20),"Im");
        auto trail=[&](int a,int b,QColor color){
            if(b<=a)return;
            QPolygonF path;
            for(int j=a;j<=b;++j)path<<at(j);
            p.setPen(QPen(color,1.35));p.drawPolyline(path);
        };
        trail(index,end,QColor("#394967"));
        trail(0,index,mint);
        auto cur=at(index);
        if(index>0){
            for(int j=std::max(index-60,0);j<index;++j){
                p.setPen(Qt::NoPen);p.setBrush(mint);p.drawEllipse(at(j),2.7,2.7);
            }
            QLineF move(at(index-1),cur);p.setPen(QPen(warm,2));p.drawLine(move);
            if(move.length()>32){
                auto v=(cur-move.p1())/move.length();
                auto h=move.pointAt(.60),d=QPointF(-v.y(),v.x())*4;
                p.drawLine(h,h-8*v+d);p.drawLine(h,h-8*v-d);
            }
        }
        auto tag=[&](QPointF pos,QString text,QColor color){
            dot(p,pos,color);
            auto len=p.fontMetrics().horizontalAdvance(text)+12;
            QRectF box(std::min(pos.x()+8,width()-len-5.),pos.y()-31,len,22);
            p.setPen(Qt::NoPen);p.setBrush(ink);p.drawRoundedRect(box,5,5);
            p.setPen(color);p.drawText(box,Qt::AlignCenter,text);
        };
        if(index&&QLineF(cur,at(0)).length()>52)tag(at(0),"z₀",mint);
        tag(cur,"n = "+QString::number(index),warm);
    }
public:
    int index=0;
    bool all=false;
    void reset(const Trace& tr){
        zs.clear();index=0;
        for(auto& z:tr.points) zs.push_back({std::strtod(z.re.c_str(),nullptr),std::strtod(z.im.c_str(),nullptr)});
        update();
    }
};

QString explanation(Formula f){
    auto rule=q(f.step).simplified().remove(' ');
    QString reason;
    if(rule=="z^2+c")
        reason="На каждом шаге возводим z в квадрат и прибавляем выбранную точку c.";
    if(rule=="z^2+k")
        reason="На каждом шаге возводим z в квадрат и прибавляем постоянную k.";
    if(rule=="conj(z)^2+c")
        reason="Отражаем z относительно горизонтальной оси, возводим результат в квадрат и прибавляем c.";
    if(rule=="fold(z)^2+c")
        reason="Берём модуль каждой координаты, возводим полученное число в квадрат и прибавляем c.";
    if(rule=="z^3+c")
        reason="Куб z равен (x³ − 3xy²) + i(3x²y − y³). Прибавляем к нему c.";
    auto expr=[](std::string v){return "<b style='color:#86e5df'>"+q(v).toHtmlEscaped()+"</b>";};
    auto initial=q(f.initial).trimmed();
    QString start=initial=="c"?"Начинаем в выбранной точке.":initial=="0"?"Начинаем в начале координат.":
        "Вычисляем начальное значение один раз.";
    QString stop=q(f.stop).simplified().remove(' ')=="abs(z)>16"?
        "Как только точка окажется дальше 16 от начала координат, расчёт закончится.":
        "Как только сравнение истинно, расчёт закончится. Здесь zprev — значение до шага.";
    auto param=[](double x){return QLocale::c().toString(x,'g',QLocale::FloatingPointShortest);};
    return "<h3>Начало</h3>"+expr("z₀ = "+f.initial)+"<p>"+start+
        " Точка кадра c фиксирована. Параметры задают k = a + bi.<br>a = "+param(f.a)+" &nbsp; b = "+param(f.b)+
        "</p><h3>Один шаг</h3>"+expr("z ← "+f.step)+
        "<p>Подставьте предыдущее z в правую часть. Первый шаг имеет номер n = 1. "+reason+
        "</p><h3>Проверка после шага</h3>"+expr(f.stop)+"<p>"+stop+
        " Если шаги закончились раньше, дальнейшее поведение неизвестно.</p>"
        "<h3>Как читать выражения</h3>У числа z = x + yi две координаты. По горизонтали откладываем x = re(z), "
        "вверх — y = im(z). Поскольку i² = −1,<p><b>z² = (x² − y²) + 2xyi.</b></p>"
        "abs(z) = √(x² + y²) — расстояние до нуля. abs(z − zprev) — длина последнего шага.<p>"
        "conj(z) = x − yi<br>fold(z) = |x| + |y|i</p>"
        "Знак * означает умножение, / — деление, ^ — степень. Деление на ноль не определено.";
}

QLabel* label(QBoxLayout* l,QString name,QString text={}){
    auto a=new QLabel(text);a->setObjectName(name);a->setTextFormat(Qt::PlainText);
    l->addWidget(a);return a;
}
QPushButton* button(QBoxLayout* l,QString text,std::function<void()> fn){
    auto b=new QPushButton(text);b->setAutoDefault(false);l->addWidget(b);
    b->setCursor(Qt::PointingHandCursor);
    QObject::connect(b,&QPushButton::clicked,b,std::move(fn));return b;
}
QHBoxLayout* row(QVBoxLayout* column){
    auto h=new QHBoxLayout;column->addLayout(h);return h;
}
QString numberPair(const std::string& a,const std::string& b){
    auto y=compact(b,8);QString sep=y.startsWith('-')?" − ":" + ";
    if(y.startsWith('-'))y.remove(0,1);
    return compact(a,8)+sep+y+"i";
}

class Study : public QDialog {
    Canvas& canvas;
    const View source;
    const QSize sizePx;
    View active;
    Trace tr;
    Map* map=new Map;
    Plane* plane=new Plane;
    QStackedWidget* images=new QStackedWidget;
    QTabWidget* panel=new QTabWidget;
    QTextBrowser* guide=new QTextBrowser;
    QSlider* slider=new QSlider(Qt::Horizontal);
    QCheckBox* all=new QCheckBox("Вся орбита");
    QTimer play,frame;
    QPushButton *prev,*next,*animate,*graph,*pick,*step;
    QLabel *title,*legend,*selected,*location,*status,*rule,*before,*values,*stop,*parameters;

    void pause(){
        play.stop();animate->setText("Пуск");
    }
    void page(bool selecting){
        if(selecting)pause();
        graph->setChecked(!selecting);pick->setChecked(selecting);
        images->setCurrentIndex(selecting?1:0);
        all->setEnabled(!selecting);
        legend->setText(selecting?"Щёлкните по фракталу, чтобы изучить центр пикселя.":
                                  "Оранжевый — текущий шаг. Масштаб осей одинаков.");
    }
    void shortRule(QLabel* a,QString text){
        a->setText(text.size()>40?text.left(39)+"…":text);
        a->setToolTip(text.toHtmlEscaped());a->setWordWrap(true);
    }
    void display(int i){
        int last=slider->maximum();
        if(i==last)pause();
        plane->index=i;plane->update();
        prev->setEnabled(i>0);next->setEnabled(i<last);
        animate->setEnabled(last>0);
        step->setEnabled(last>0);
        step->setText(tr.points.empty()?"Нет шагов":QString("n = %1 / %2").arg(i).arg(last));
        const auto& f=active.formula;
        shortRule(rule,i?"z ← "+q(f.step):"z₀ = "+q(f.initial));
        before->setText(i?"Было    "+numberPair(tr.points[i-1].re,tr.points[i-1].im):
                          "Начальное значение");
        if(!tr.points.empty()){
            const auto& z=tr.points[i];
            values->setText("Re z   "+compact(z.re)+"\nIm z   "+compact(z.im)+"\n|z|    "+compact(z.magnitude));
        } else values->clear();
        shortRule(stop,"Условие   "+q(f.stop));
        if(i==last && tr.end==TraceEnd::Invalid)
            status->setText(QString("Шаг %1 не определён. Проверьте формулу, в том числе деление на ноль.")
                            .arg(tr.points.size()));
        else if(i==last && tr.end==TraceEnd::Limit)
            status->setText("Достигнут лимит. Условие ни разу не выполнилось. Что будет дальше, неизвестно.");
        else if(i==last)
            status->setText("Условие впервые выполнилось. Расчёт закончен.");
        else status->setText(i?"Условие пока не выполнено.":"Первая проверка будет после шага 1.");
    }
    void showOrbit(View v,Trace t,QString origin,std::optional<QPoint> pixel={}){
        pause();active=std::move(v);tr=std::move(t);
        map->selected=pixel;map->update();
        plane->reset(tr);all->setChecked(false);
        title->setText("Орбита точки   /   "+q(active.formula.name));
        location->setText(origin+"   ·   лимит "+QString::number(active.limit));
        selected->setText("Re c   "+compact(tr.re)+"\nIm c   "+compact(tr.im));
        const auto& f=active.formula;
        auto expressions=q(f.initial+" "+f.step+" "+f.stop);
        parameters->setVisible(expressions.contains(QRegularExpression("\\b(k|a|b)\\b")));
        auto param=[](double x){return QLocale::c().toString(x,'g',QLocale::FloatingPointShortest);};
        parameters->setText("k = a + bi      a = "+param(f.a)+"    b = "+param(f.b));
        guide->setHtml(explanation(active.formula));
        QSignalBlocker lock(slider);slider->setRange(0,std::max(0,int(tr.points.size())-1));
        slider->setValue(std::min(1,slider->maximum()));
        panel->setCurrentIndex(0);page(false);
        display(slider->value());
    }
    void fromPixel(QPoint p){
        auto t=tracePixel(source,sizePx.width(),sizePx.height(),p.x(),p.y());
        showOrbit(source,std::move(t),QString("Пиксель  (%1, %2)").arg(p.x()).arg(p.y()),p);
    }
    QString details(){
        int i=slider->value();
        auto f=active.formula;
        QString s=q(f.name)+"\nz0 = "+q(f.initial)+"\nz ← "+q(f.step)+"\n"+q(f.stop)+
            "\na = "+QLocale::c().toString(f.a,'g',QLocale::FloatingPointShortest)+
            "\nb = "+QLocale::c().toString(f.b,'g',QLocale::FloatingPointShortest)+
            "\nRe c = "+q(tr.re)+"\nIm c = "+q(tr.im);
        if(!tr.points.empty()) {
            auto& z=tr.points[i];
            s+="\nn = "+QString::number(i)+"\nRe z = "+q(z.re)+"\nIm z = "+q(z.im)+"\n|z| = "+q(z.magnitude);
        }
        return s;
    }
    void enter(){
        pause();
        QDialog d(this);d.setWindowTitle("Координаты точки");d.resize(490,280);
        auto l=new QVBoxLayout(&d);
        label(l,"section",q(active.formula.name));
        label(l,"minor","Можно вводить десятичные числа с точкой или запятой и запись вида 1e-30.")->setWordWrap(true);
        auto add=[&](QString name,const std::string& s){
            auto h=row(l);label(h,"",name)->setFixedWidth(62);
            auto field=new QLineEdit(q(s));field->setAccessibleName(name);h->addWidget(field);
            field->setCursorPosition(0);return field;
        };
        auto x=add("Re c",tr.re), y=add("Im c",tr.im);
        auto limit=add("Лимит",std::to_string(active.limit));
        auto failure=label(l,"minor");failure->setWordWrap(true);failure->setStyleSheet("color:#ffbc82");
        auto h=row(l);h->addStretch();
        button(h,"Отмена",[&]{d.reject();});
        button(h,"Рассчитать",[&]{
            auto coord=[](QLineEdit* e){return e->text().trimmed().replace(',','.').replace("−","-").toStdString();};
            View v=active;v.limit=limit->text().toInt();
            if(v.limit<1||v.limit>4096){failure->setText("Выберите от 1 до 4096 шагов.");return;}
            try{
                showOrbit(v,tracePoint(v,coord(x),coord(y)),"Ручной ввод");
                d.accept();
            }catch(const std::exception& ex){failure->setText(QString::fromUtf8(ex.what()));}
        })->setDefault(true);
        x->setFocus();x->selectAll();d.exec();
    }
    void stepsTab(){
        auto sc=new QScrollArea;sc->setWidgetResizable(true);
        auto w=new QWidget;w->setObjectName("rail");sc->setWidget(w);
        auto l=new QVBoxLayout(w);l->setContentsMargins(17,18,17,14);l->setSpacing(8);
        auto r=row(l);label(r,"section","Точка c");r->addStretch();
        button(r,"Задать точку…",[this]{enter();});
        location=label(l,"minor");location->setToolTip("Номера столбца и строки от левого верхнего угла, начиная с нуля.");
        selected=label(l,"coords");parameters=label(l,"minor");parameters->setWordWrap(true);
        l->addSpacing(12);
        rule=label(l,"accent");before=label(l,"minor");
        before->setWordWrap(true);
        values=label(l,"coords");values->setStyleSheet("color:#ffbd79;font:16px Consolas;");
        values->ensurePolished();
        values->setMinimumHeight(3*values->fontMetrics().lineSpacing()+2);
        for(auto a:{rule,selected,values})a->setTextInteractionFlags(Qt::TextSelectableByMouse);
        l->addSpacing(8);stop=label(l,"accent");
        status=label(l,"");status->setWordWrap(true);
        l->addStretch();
        label(l,"minor","Числа на экране округлены. Расчёт — 768 бит.")->setWordWrap(true);
        button(l,"Скопировать шаг без сокращений",[this]{
            QApplication::clipboard()->setText(details());
            QToolTip::showText(QCursor::pos(),"Числа и формула скопированы",this);
        });
        panel->addTab(sc,"Шаги");
    }
    void loadFrame(){
        map->image=canvas.result();
        if(!map->image.isNull()){frame.stop();map->update();}
    }
public:
    Study(Canvas& c,std::optional<QPointF> pos) : QDialog(c.window()),canvas(c),source(c.v),sizePx(c.pixels()){
        setWindowTitle("Орбита — Обучение");
        setWindowFlags(windowFlags()|Qt::WindowMaximizeButtonHint);
        setStyleSheet(R"(
            QTabWidget::pane {border:1px solid #27334b;background:#131a2c;}
            QTabBar::tab {background:#1a2237; color:#b8c8e0; padding:10px 14px;}
            QTabBar::tab:selected {color:#8befdf; background:#233348; border-bottom:2px solid #70dfd0;}
            QTextBrowser {background:#131a2c; color:#eef3ff; border:none; padding:10px;}
        )");
        auto outer=new QVBoxLayout(this);outer->setContentsMargins(20,16,20,18);outer->setSpacing(12);
        auto head=row(outer);title=label(head,"title");title->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);
        head->setStretch(0,1);
        button(head,"К фракталу",[this]{accept();});
        if(source.carpet)label(outer,"minor","У геометрического узора нет орбиты z. Для занятий открыта формула Мандельброта.")->setWordWrap(true);
        auto body=row(outer);body->setSpacing(16);
        auto left=new QVBoxLayout;left->setSpacing(10);body->addLayout(left,6);
        auto toolbar=row(left);
        graph=button(toolbar,"График",[this]{page(false);});
        pick=button(toolbar,"Выбор на кадре",[this]{page(true);});
        graph->setCheckable(true);pick->setCheckable(true);
        pick->setVisible(!source.carpet);
        toolbar->addStretch();toolbar->addWidget(all);
        all->setToolTip("Показать будущие шаги серым и вписать весь путь в окно");
        connect(all,&QCheckBox::toggled,this,[this](bool on){plane->all=on;plane->update();});
        map->setCursor(Qt::CrossCursor);
        map->pick=[this](QPoint p){
            try{fromPixel(p);}catch(const std::exception& e){QMessageBox::warning(this,"Обучение",QString::fromUtf8(e.what()));}
        };
        images->addWidget(plane);images->addWidget(map);left->addWidget(images,1);
        legend=label(left,"minor");legend->setWordWrap(true);
        slider->setAccessibleName("Номер шага");
        slider->setToolTip("Home — начало, End — последний шаг. Стрелки — по одному шагу.");
        left->addWidget(slider);
        auto transport=row(left);
        prev=button(transport,"←  Назад",[this]{pause();slider->setValue(slider->value()-1);});
        animate=button(transport,"Пуск",[this]{
            if(play.isActive()){pause();return;}
            page(false);
            if(slider->value()==slider->maximum())slider->setValue(0);
            animate->setText("Пауза");play.start(680);
        });
        next=button(transport,"Далее  →",[this]{pause();slider->setValue(slider->value()+1);});
        transport->addStretch();
        step=button(transport,"",[this]{
            pause();
            QDialog d(this);d.setWindowTitle("Переход к шагу");
            auto l=new QVBoxLayout(&d);
            label(l,"minor","Номер шага от 0 до "+QString::number(slider->maximum()));
            auto entry=new QLineEdit(QString::number(slider->value()));
            entry->setValidator(new QIntValidator(0,slider->maximum(),entry));
            l->addWidget(entry);auto bar=row(l);
            button(bar,"Отмена",[&]{d.reject();});
            auto go=button(bar,"Перейти",[&]{if(entry->hasAcceptableInput())d.accept();});
            go->setDefault(true);
            connect(entry,&QLineEdit::textChanged,&d,[&]{go->setEnabled(entry->hasAcceptableInput());});
            entry->setFocus();entry->selectAll();
            if(d.exec()){page(false);slider->setValue(entry->locale().toInt(entry->text()));}
        });
        step->setStyleSheet("color:#86e5df;padding:0 8px");
        step->setToolTip("Текущий и последний шаг. Нажмите, чтобы перейти к шагу по номеру.");
        connect(slider,&QSlider::valueChanged,this,[this](int j){page(false);display(j);});
        connect(slider,&QSlider::sliderPressed,this,[this]{pause();});
        connect(&play,&QTimer::timeout,this,[this]{slider->setValue(slider->value()+1);});
        body->addWidget(panel,4);panel->setMinimumWidth(356);
        stepsTab();
        guide->setOpenLinks(false);panel->addTab(guide,"Формула");
        panel->addTab(lessonTab([this](Formula f,std::string re,std::string im){
            View v=preset(0);v.formula=f;v.limit=32;
            showOrbit(v,tracePoint(v,re,im),"Из задания");
        }),"Задания");
        connect(panel,&QTabWidget::currentChanged,this,[this](int n){if(n==2)pause();});
        for(auto b:findChildren<QPushButton*>())b->setAutoDefault(false);
        resize(QSize(1110,690).boundedTo(c.screen()->availableGeometry().size()-QSize(48,70)));
        setMinimumSize(840,462);
        if(source.carpet){
            View v=preset(0);v.limit=32;showOrbit(v,tracePoint(v,"0","1"),"Учебный пример");
        }else{
            connect(&frame,&QTimer::timeout,this,[this]{loadFrame();});
            frame.start(250);loadFrame();
            fromPixel(pixelAt(pos.value_or(c.area().center()),c.area(),sizePx));
        }
        slider->setFocus();
    }
    bool test();
};

bool Study::test(){
    resize(1110,690);
    show();
    map->pick({4,5});
    if(!map->selected||*map->selected!=QPoint(4,5))return false;
    auto v=preset(0);v.limit=8;
    showOrbit(v,tracePoint(v,"0","1"),"Учебный пример");
    next->click();
    if(!details().contains("n = 2\nRe z = -1\nIm z = 1")||plane->index!=2)return false;
    prev->click();prev->click();
    if(plane->index!=0||prev->isEnabled())return false;
    animate->click();slider->setValue(8);
    if(play.isActive()||next->isEnabled()||!status->text().contains("лимит"))return false;
    v.formula.initial="1/c";
    showOrbit(v,tracePoint(v,"0","0"),"");
    if(!values->text().isEmpty()||next->isEnabled()||!status->text().contains("не определён"))return false;
    v.formula=formulas[1];v.limit=256;
    showOrbit(v,tracePoint(v,"0.17","0.5"),"Ручной ввод");
    slider->setValue(6);
    QApplication::processEvents();
    QDir dir("results/stage5");
    if(!dir.mkpath(".") || !grab().save(dir.filePath("study.png")))return false;
    return lessonTest();
}
}

void study(Canvas& c,std::optional<QPointF> pos){
    try{Study dialog(c,pos);dialog.exec();}
    catch(const std::exception& e){QMessageBox::warning(&c,"Обучение",QString::fromUtf8(e.what()));}
}
bool studyTest(Canvas& c){
    const auto old=c.v;
    return pixelAt({12.5,23.5},{10,20,50,40},{100,80})==QPoint(5,7)
        && Study(c,{}).test() && old==c.v;
}

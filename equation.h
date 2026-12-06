#pragma once
#include "canvas.h"

// A modal editor keeps unfinished expressions separate from the live project.
class Equation : public QWidget {
    Canvas* canvas;
    QComboBox* choice;
    QLabel* preview;
    QWidget* parameters;
    QSlider* sliders[2];
    QLabel* values[2];
    std::optional<Formula> active;
    static QString q(const std::string& s){return QString::fromStdString(s);}

    void edit() {
        const Formula original=canvas->v.formula;
        Formula f=original;
        QDialog d(this);
        d.setWindowTitle("Редактор формулы");
        d.resize(570,500);
        auto box=new QVBoxLayout(&d);box->setContentsMargins(22,18,22,20);box->setSpacing(12);
        auto text=[&](QString s,QString kind="minor") {
            auto l=new QLabel(s);l->setObjectName(kind);l->setWordWrap(true);l->setTextFormat(Qt::PlainText);
            box->addWidget(l);return l;
        };
        text("Правило построения", "title");
        auto fields=new QFormLayout;fields->setSpacing(9);box->addLayout(fields);
        auto line=[&](QString title,QString value,int len=512) {
            auto input=new QLineEdit(value);input->setMaxLength(len);input->setAccessibleName(title);
            fields->addRow(title,input);return input;
        };
        auto name=line("Название",q(f.name),64);
        auto start=line("Начальное z",q(f.initial));
        auto next=line("Следующее z",q(f.step));
        auto stop=line("Условие остановки",q(f.stop));
        auto a=line("a = Re(k)",QString::number(f.a,'g',QLocale::FloatingPointShortest),64);
        auto b=line("b = Im(k)",QString::number(f.b,'g',QLocale::FloatingPointShortest),64);
        text("c — точка изображения, k = a + b*i. После каждого шага проверяется условие остановки. n — номер шага, zprev — предыдущее z в условии.");
        text("Используйте + − * /, степени ^0…^12, скобки, re, im, abs, conj и fold. Для сравнения — <, <=, > или >=. Например, abs(z-zprev)<0.001.");
        text("conj меняет знак мнимой части. fold берёт модули обеих частей. Дробные числа в формулах пишутся с точкой.");
        auto report=text("", "accent");
        auto keep=new QCheckBox("Сохранить текущий центр, масштаб и лимит шагов");
        keep->setChecked(!mandelbrot(f));box->addWidget(keep);
        auto row=new QHBoxLayout;box->addLayout(row);row->addStretch();
        auto cancel=new QPushButton("Отмена");auto apply=new QPushButton("Применить");
        row->addWidget(cancel);row->addWidget(apply);apply->setDefault(true);
        auto check=[&] {
            bool va=false,vb=false;
            f.name=name->text().trimmed().toStdString();
            auto expr=[](QLineEdit* input){return input->text().trimmed().replace(QChar(0x2212),'-').toStdString();};
            f.initial=expr(start); f.step=expr(next); f.stop=expr(stop);
            f.a=a->text().replace(',','.').toDouble(&va);f.b=b->text().replace(',','.').toDouble(&vb);
            QString err=q(formulaError(f));
            if(f.name.empty())err="Укажите название формулы";
            for(QChar ch:name->text().trimmed())
                if(ch.category()==QChar::Other_Control)err="В названии недопустимы управляющие символы";
            if(!va||!vb||!std::isfinite(f.a)||!std::isfinite(f.b)||std::max(std::abs(f.a),std::abs(f.b))>1e6)
                err="Введите числа от −1 000 000 до 1 000 000 для a и b";
            View scene=keep->isChecked()?canvas->v:preset(0);scene.formula=f;
            apply->setEnabled(err.isEmpty());
            report->setStyleSheet(err.isEmpty()?"color:#86e5df;":"color:#ffa88c;");
            report->setText(!err.isEmpty()?err:!Canvas::cpu(scene)?"Формула готова · Vulkan":
                formulaDeep(scene)?"CPU · MPFR. Полный кадр может занять несколько минут. Esc остановит расчёт.":
                                   "Формула готова · CPU. Расчёт можно остановить клавишей Esc.");
        };
        for(auto l:{name,start,next,stop,a,b})connect(l,&QLineEdit::textChanged,&d,check);
        connect(keep,&QCheckBox::toggled,&d,check);
        connect(cancel,&QPushButton::clicked,&d,&QDialog::reject);
        connect(apply,&QPushButton::clicked,&d,&QDialog::accept);
        check();
        if(d.exec()!=QDialog::Accepted)return;
        if(!keep->isChecked())canvas->home(f);
        else {auto view=canvas->v;view.formula=f;canvas->select(view);}
    }
public:
    explicit Equation(Canvas* c):canvas(c) {
        auto box=new QVBoxLayout(this);box->setContentsMargins(0,0,0,0);box->setSpacing(6);
        auto row=new QHBoxLayout;box->addLayout(row);
        auto heading=new QLabel("Формула");heading->setObjectName("section");row->addWidget(heading);
        row->addStretch();
        auto b=new QPushButton("Редактор…");b->setStyleSheet("min-height:25px;color:#9adeff;");
        row->addWidget(b);b->setCursor(Qt::PointingHandCursor);
        connect(b,&QPushButton::clicked,this,[this]{edit();});
        choice=new QComboBox; choice->setAccessibleName("Тип формулы");box->addWidget(choice);
        choice->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Fixed);choice->setFocusPolicy(Qt::StrongFocus);
        choice->installEventFilter(this);
        for(auto& f:formulas)choice->addItem(q(f.name));
        connect(choice,&QComboBox::activated,this,[this](int i){
            if(i<int(formulas.size()))canvas->home(formulas[i]);
        });
        preview=new QLabel;preview->setObjectName("coords");preview->setTextFormat(Qt::PlainText);
        preview->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred); box->addWidget(preview);
        parameters=new QWidget;box->addWidget(parameters);
        auto params=new QVBoxLayout(parameters);params->setContentsMargins(0,0,0,0);
        for(int i=0;i<2;++i) {
            auto row=new QHBoxLayout;params->addLayout(row);
            row->addWidget(new QLabel(i?"b":"a"));
            auto s=sliders[i]=new QSlider(Qt::Horizontal);s->setRange(-2000,2000);row->addWidget(s,1);
            s->setToolTip("Диапазон от −2 до 2. Другие значения можно указать в редакторе.");
            s->setAccessibleName(i?"Мнимая часть k":"Действительная часть k");
            auto number=values[i]=new QLabel;number->setObjectName("accent");
            number->setFixedWidth(68);number->setAlignment(Qt::AlignRight);row->addWidget(number);
            connect(s,&QSlider::valueChanged,this,[=,this](int val){
                canvas->parameter(i,val/1000.);
            });
        }
    }
    bool eventFilter(QObject* o,QEvent* e) override {
        if(o==choice&&e->type()==QEvent::Wheel){e->ignore();return true;}
        return QWidget::eventFilter(o,e);
    }
    void sync(const Formula& f) {
        if(active&&*active==f)return;
        active=f;
        QSignalBlocker lock(choice);
        int custom=int(formulas.size());
        if(choice->count()>custom)choice->removeItem(custom);
        int i=int(std::find(formulas.begin(),formulas.end(),f)-formulas.begin());
        if(i==custom)choice->addItem("✎  "+q(f.name));
        choice->setCurrentIndex(i);
        const auto step=q(f.step);
        preview->setText("z ← "+(step.size()>24?step.left(23)+"…":step));
        preview->setToolTip("Начало · "+q(f.initial)+"\nШаг · "+step+"\nОстановка · "+q(f.stop));
        static QRegularExpression hasParam("\\b[kab]\\b");
        parameters->setVisible((q(f.initial)+" "+step+" "+q(f.stop)).contains(hasParam));
        for(int j=0;j<2;++j) {
            QSignalBlocker guard(sliders[j]);double value=j?f.b:f.a;
            sliders[j]->setValue(qRound(std::clamp(value,-2.,2.)*1000));
            values[j]->setText(QString::number(value,'g',5));
            values[j]->setToolTip(QString::number(value,'g',QLocale::FloatingPointShortest));
        }
    }
};

#include "lessons.h"
#include <QApplication>
#include <QComboBox>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QRegularExpression>
#include <QScrollArea>
#include <QScrollBar>
#include <QTimer>
#include <QVBoxLayout>
#include <array>
#include <algorithm>

namespace {
using ShowOrbit=std::function<void(Formula,std::string,std::string)>;
struct Lesson {
    const char *title,*start,*prompt,*hint,*solution,*answer,*re,*im;
    Formula f={};
};
const Lesson lessons[]{
    {"Три шага","z₀ = 0      c = 1",
     "Чему равно z₃ после трёх шагов?",
     "Возведите текущее значение в квадрат и прибавьте 1. Начните с нуля.",
     "z₁ = 0² + 1 = 1\nz₂ = 1² + 1 = 2\nz₃ = 2² + 1 = 5",
     "5","1","0"},
    {"Граница остановки","z₀ = 0      c = 2",
     "После каждого шага проверяем |z| > 2. На каком шаге впервые остановимся?",
     "Знак > означает строгое неравенство. Что произойдёт, если |z| = 2?",
     "z₁ = 2. Равенства 2 недостаточно.\nz₂ = 2² + 2 = 6. Теперь |z₂| > 2. Остановка на шаге 2.",
     "2","2","0",{"Мандельброт","0","z^2+c","abs(z)>2"}},
    {"Период орбиты","z₀ = 0      c = −1",
     "Через сколько шагов орбита впервые вернётся к z₀? Это число называют периодом.",
     "Если z снова станет нулём, что получится на следующем шаге?",
     "z₁ = −1, затем z₂ = (−1)² − 1 = 0. Из нуля мы снова попадём в −1. Цикл повторяется через 2 шага.",
     "2","-1","0"},
    {"Комплексный квадрат","z₀ = 0      c = i",
     "Найдите действительную часть z₂. На графике это координата по горизонтали.",
     "z₁ = i. Используйте равенство i² = −1.",
     "z₁ = 0² + i = i\nz₂ = i² + i = −1 + i\nДействительная часть равна −1.",
     "-1","0","1"},
    {"Квадрат модуля","z₀ = 0      c = 1 + 2i",
     "Чему равен |z₂|², квадрат расстояния от z₂ до начала координат?",
     "Для z = x + yi имеем z² = x² − y² + 2xyi и |z|² = x² + y².",
     "z₁ = 1 + 2i\nz₂ = (1 + 2i)² + 1 + 2i = −2 + 6i\n|z₂|² = (−2)² + 6² = 40",
     "40","1","2"},
    {"Точка Жюлиа","z₀ = 0,5 + i      k = −0,75",
     "Найдите действительную часть z₂. В этой формуле выбранная точка задаёт z₀, а k постоянно.",
     "Если z = x + yi, после шага действительная часть равна x² − y² − 0,75, а мнимая часть равна 2xy.",
     "z₁ = (0,5 + i)² − 0,75 = −1,5 + i\nz₂ = (−1,5 + i)² − 0,75 = 0,5 − 3i\nДействительная часть равна 0,5.",
     "0.5","0.5","1",{"Жюлиа","c","z^2+k","abs(z)>16",-0.75,0}},
    {"Прогноз по циклу","z₀ = 0      c = i",
     "Чему равна мнимая часть z на шаге 2027? Найдите закономерность по первым четырём шагам.",
     "Сравните z₂ и z₄. Какие точки дальше будут появляться на нечётных шагах?",
     "z₁ = i, z₂ = −1 + i\nz₃ = (−1 + i)² + i = −i\nz₄ = (−i)² + i = −1 + i = z₂\n"
     "С шага 2 значения чередуются. На нечётных шагах начиная с 3 получаем −i. Мнимая часть на шаге 2027 равна −1.",
     "-1","0","1"},
};
constexpr int count=int(std::size(lessons));
struct Progress {
    int current=0;
    std::array<bool,count> solved{};
};
Progress session;

// All the exercises have exact terminating decimal answers.
QString normalized(QString t) {
    t=t.trimmed().replace(QChar(0x2212),'-').replace(',','.');
    static const QRegularExpression rx(R"(^[+-]?(?:[0-9]+(?:\.[0-9]*)?|\.[0-9]+)$)");
    if(!rx.match(t).hasMatch())return {};
    bool negative=t.startsWith('-');
    if(negative || t.startsWith('+'))t.removeFirst();
    if(t.contains('.')) {
        while(t.endsWith('0'))t.chop(1);
        if(t.endsWith('.'))t.chop(1);
    }
    while(t.startsWith('0'))t.removeFirst();
    if(t.isEmpty())return "0";
    if(t.startsWith('.'))t.prepend('0');
    if(negative)t.prepend('-');
    return t;
}

class Practice : public QWidget {
    Progress& progress;
    QComboBox *select;
    QLabel *score,*rule,*prompt,*feedback,*explanation;
    QScrollArea *area;
    QLineEdit *entry;
    QPushButton *submit,*hint,*solution,*graph,*next;
    int index()const { return select->currentIndex(); }
    const Lesson& lesson()const { return lessons[index()]; }
    void status() {
        for(int i=0;i<count;++i)
            select->setItemText(i,QString("%1 · %2%3").arg(i+1).arg(lessons[i].title)
                                      .arg(progress.solved[i]?"  ✓":""));
        int n=std::count(progress.solved.begin(),progress.solved.end(),true);
        score->setText(n==count?"Все задания решены":QString("Решено %1 из %2").arg(n).arg(count));
    }
    void scrollTo(QLabel* text) {
        QTimer::singleShot(0,this,[this,text] {
            if(text->isVisible())area->ensureWidgetVisible(text,0,8);
        });
    }
    void explain(QPushButton* source) {
        if(source!=hint)hint->setChecked(false);
        if(source!=solution)solution->setChecked(false);
        explanation->setText(source==hint?lesson().hint:lesson().solution);
        explanation->setVisible(source->isChecked());
        if(source->isChecked())scrollTo(explanation);
    }
    void checkAnswer() {
        QString value=normalized(entry->text());
        bool correct=value==lesson().answer;
        feedback->setStyleSheet(correct?"color:#86e5df;":"color:#ffbd83;");
        if(correct) {
            feedback->setText("Верно! Сверьте ход решения с разбором.");
            progress.solved[index()]=true;status();
        } else {
            feedback->setText(value.isEmpty()?
                "Введите одно число. Для дробной части можно использовать точку или запятую.":
                "Пока неверно. Попробуйте ещё раз или откройте подсказку.");
            entry->setFocus();entry->selectAll();
        }
        feedback->show();scrollTo(feedback);
    }
    void load() {
        progress.current=index();
        const auto& row=lesson();
        rule->setText(QString(row.f.initial=="c"?"zₙ₊₁ = zₙ² + k\n":"zₙ₊₁ = zₙ² + c\n")+row.start);
        prompt->setText(row.prompt);
        next->setText(index()+1==count?"К первому":"Далее");
        entry->clear();feedback->hide();
        hint->setChecked(false);solution->setChecked(false);explanation->hide();
        area->verticalScrollBar()->setValue(0);
    }
public:
    explicit Practice(ShowOrbit demo,Progress& progress):progress(progress) {
        setObjectName("rail");
        auto outer=new QVBoxLayout(this);
        outer->setContentsMargins(8,10,8,8);outer->setSpacing(8);
        auto label=[](QBoxLayout* lay,const char* name) {
            auto text=new QLabel;text->setObjectName(name);
            text->setTextFormat(Qt::PlainText);text->setWordWrap(true);
            lay->addWidget(text);return text;
        };
        auto button=[](QBoxLayout* lay,const char* text) {
            auto b=new QPushButton(text);b->setAutoDefault(false);
            b->setCursor(Qt::PointingHandCursor);lay->addWidget(b);return b;
        };
        select=new QComboBox;select->setAccessibleName("Учебное задание");
        select->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
        for(const auto& row:lessons)select->addItem(row.title);
        outer->addWidget(select);
        area=new QScrollArea;area->setWidgetResizable(true);area->setFrameShape(QFrame::NoFrame);
        auto inner=new QWidget;inner->setObjectName("rail");
        auto body=new QVBoxLayout(inner);body->setContentsMargins(10,10,10,10);body->setSpacing(10);
        rule=label(body,"section");rule->setStyleSheet("color:#9adeff;");
        prompt=label(body,"");
        auto answerRow=new QHBoxLayout;body->addLayout(answerRow);
        entry=new QLineEdit;entry->setMaxLength(128);entry->setPlaceholderText("Ваш ответ");
        entry->setAccessibleName("Числовой ответ");answerRow->addWidget(entry,1);
        submit=button(answerRow,"Проверить");
        submit->setStyleSheet("QPushButton{background:#8acff9;color:#0a172d;font-weight:600;}"
                              "QPushButton:hover{background:#b2e2ff;}");
        feedback=label(body,"minor");
        auto support=new QHBoxLayout;body->addLayout(support);
        hint=button(support,"Подсказка");solution=button(support,"Разбор");
        explanation=label(body,"");explanation->setStyleSheet("color:#cbd8f4;");
        graph=button(body,"Показать орбиту");
        graph->setToolTip("Открыть точку задания в учебном режиме. Проект останется прежним.");
        body->addStretch();area->setWidget(inner);outer->addWidget(area,1);
        auto foot=new QHBoxLayout;outer->addLayout(foot);
        score=label(foot,"accent");foot->setStretch(0,1);
        score->setToolTip("Прогресс хранится до выхода из приложения.");
        next=button(foot,"Далее");
        status();select->setCurrentIndex(progress.current);load();
        connect(select,&QComboBox::currentIndexChanged,this,[this]{load();});
        connect(entry,&QLineEdit::textEdited,feedback,&QLabel::hide);
        connect(entry,&QLineEdit::returnPressed,this,[this]{checkAnswer();});
        connect(submit,&QPushButton::clicked,this,[this]{checkAnswer();});
        for(auto b:{hint,solution}) {
            b->setCheckable(true);
            connect(b,&QPushButton::clicked,this,[this,b]{explain(b);});
        }
        connect(graph,&QPushButton::clicked,this,[this,demo] {
            const auto& l=lesson();demo(l.f,l.re,l.im);
        });
        connect(next,&QPushButton::clicked,this,[this] {select->setCurrentIndex((index()+1)%count);});
    }
    static bool test();
};

bool Practice::test() {
    Progress state;
    int calls=0;
    Practice p([&](Formula f,std::string re,std::string im) {
        const auto& row=lessons[state.current];
        if(f==row.f && re==row.re && im==row.im)++calls;
    },state);
    p.setAttribute(Qt::WA_DontShowOnScreen);
    p.resize(360,400);p.show();
    const char* answers[]{"5","+02","2,00","−1","40","0,5","-1"};
    for(int i=0;i<count;++i) {
        if(p.index()!=i || !p.feedback->isHidden())return false;
        p.entry->setText("7");p.submit->click();
        if(state.solved[i] || p.feedback->isHidden())return false;
        p.hint->click();
        if(p.explanation->isHidden() || p.explanation->text().isEmpty())return false;
        p.solution->click();
        if(state.solved[i] || p.hint->isChecked() || p.explanation->text()!=lessons[i].solution)return false;
        p.entry->setText(answers[i]);p.submit->click();
        if(!state.solved[i])return false;
        p.graph->click();
        QApplication::processEvents();
        if(p.width()>360 || p.area->horizontalScrollBar()->maximum()!=0)return false;
        p.next->click();
    }
    Practice again({},state);
    return calls==count && p.index()==0 && again.score->text()=="Все задания решены"
        && normalized(" .500 ")=="0.5" && normalized("1.0,5").isEmpty()
        && normalized("4.9999999999999999999")!="5";
}
}

QWidget* lessonTab(ShowOrbit demonstrate) {return new Practice(std::move(demonstrate),session);}
bool lessonTest() {return Practice::test();}

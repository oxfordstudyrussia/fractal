#include "pattern.h"
#include <QtWidgets>
#include <cmath>
#include <array>
#include <utility>

namespace {
constexpr uint32_t mask(const char* cells) {
    uint32_t bits=0;
    for(int i=0;cells[i];++i)if(cells[i]=='.') bits|=1u<<i;
    return bits;
}
struct Template { const char* name; Pattern p; };
constexpr Template forms[]={
    {"Ковёр Серпинского",{3,1u<<4}},
    {"Крест Вичека",{3,mask(".#." "###" ".#.")}},
    {"Диагонали",{3,mask("#.#" ".#." "#.#")}},
    {"Окно",{5,1u<<12}},
    {"Витраж",{5,mask("#####" "#.#.#" "##.##" "#.#.#" "#####")}},
    {"Шахматная доска",{5,mask("#.#.#" ".#.#." "#.#.#" ".#.#." "#.#.#")}}
};
constexpr int count=int(std::size(forms));

class Combo : public QComboBox {
    void wheelEvent(QWheelEvent *e) override {e->ignore();}
    void paintEvent(QPaintEvent *e) override {
        QComboBox::paintEvent(e);
        QPainter p(this);p.setRenderHint(QPainter::Antialiasing);
        p.setPen(QPen(QColor("#bac7e1"),1.6));
        p.translate(width()-17,height()*.5);
        p.drawPolyline(QPolygonF{{-4,-2},{0,2},{4,-2}});
    }
};

class Panel : public QWidget {
    Pattern value{0,0};
    std::function<void(Pattern)> notify;
    Combo *choices;
    std::array<QPushButton*,25> cells;
    QLabel *dimension,*kept;

    void set(Pattern p) {
        if(p==value)return;
        load(p);
        if(notify)notify(p);
    }
    void transform(bool rotate) {
        int n=value.side;
        Pattern result{n,0};
        for(int j=0;j<n;++j)for(int i=0;i<n;++i) {
            if(!(value.holes & (1u<<(j*n+i))))continue;
            int dest=rotate ? i*n+n-1-j : j*n+n-1-i;
            result.holes|=1u<<dest;
        }
        set(result);
    }
public:
    explicit Panel(std::function<void(Pattern)> cb):notify(std::move(cb)) {
        auto layout=new QVBoxLayout(this);layout->setContentsMargins(0,0,0,0);layout->setSpacing(8);
        auto title=new QLabel("Редактор узора");title->setObjectName("section");layout->addWidget(title);
        choices=new Combo;
        choices->setAccessibleName("Образец узора и размер сетки");
        choices->setStyleSheet(R"(
            QComboBox {background:#1a2237; color:#eef3ff; border:1px solid #394765;
                border-radius:8px; font-size:14px; padding:0 4px 0 8px; min-height:34px;}
            QComboBox:hover, QComboBox:focus {border-color:#7dd9ff;}
            QComboBox::drop-down {border:0; width:22px;}
            QComboBox::down-arrow {image:none;}
            QComboBox QAbstractItemView {color:#eef3ff; background:#1a2237;
                selection-background-color:#335375; selection-color:white;outline:none;}
        )");
        choices->setItemDelegate(new QStyledItemDelegate(choices));
        for(auto f:forms) {
            choices->addItem(QString("%1×%1    %2").arg(f.p.side).arg(f.name));
            choices->setItemData(choices->count()-1,QSize(208,31),Qt::SizeHintRole);
        }
        layout->addWidget(choices);
        connect(choices,&QComboBox::activated,this,[this](int i){if(i>=0 && i<count)set(forms[i].p);});
        auto row=new QHBoxLayout;layout->addLayout(row);row->setSpacing(10);
        auto grid=new QWidget;grid->setFixedSize(132,132);row->addWidget(grid);
        grid->setStyleSheet(R"(
            QPushButton {padding:0; min-height:0px; border-radius:4px;
                background:#0a1120; border:1px solid #485875;}
            QPushButton:checked {background:#88d6f8; border:1px solid #adeaff;}
            QPushButton:hover, QPushButton:focus {border:2px solid #ffbd77;}
        )");
        for(int j=0;j<25;++j) {
            auto b=new QPushButton(grid);cells[j]=b;b->setCheckable(true);
            b->setCursor(Qt::PointingHandCursor);
            connect(b,&QPushButton::clicked,this,[this,b,j] {
                auto next=value;next.holes^=1u<<j;
                auto error=patternError(next);
                if(!error.empty()) {
                    b->setChecked(!(value.holes&(1u<<j)));
                    QToolTip::showText(b->mapToGlobal(b->rect().bottomLeft()),QString::fromStdString(error),b);
                } else set(next);
            });
        }
        auto info=new QVBoxLayout;row->addLayout(info,1);info->setSpacing(4);
        auto button=[&](QString text,QString tip,bool rotate) {
            auto b=new QPushButton(text);
            b->setToolTip(tip);b->setCursor(Qt::PointingHandCursor);
            b->setStyleSheet("QPushButton {min-height:28px; padding:0 3px;}");
            connect(b,&QPushButton::clicked,this,[this,rotate]{transform(rotate);});
            info->addWidget(b);
        };
        button("Поворот","Повернуть сетку на 90° по часовой стрелке",true);
        button("Отразить","Поменять местами левую и правую стороны сетки",false);
        kept=new QLabel;kept->setObjectName("minor");kept->setAlignment(Qt::AlignCenter);
        kept->setToolTip("Число квадратов, в которых повторяется узор");
        dimension=new QLabel;dimension->setObjectName("accent");dimension->setAlignment(Qt::AlignCenter);
        info->addWidget(kept);info->addWidget(dimension);
        auto hint=new QLabel("Нажмите на ячейку. Светлые повторяют узор, тёмные вырезаются.");
        hint->setObjectName("minor");hint->setWordWrap(true);layout->addWidget(hint);
        load(Pattern{});
    }

    void load(Pattern p) {
        if(p==value || !patternError(p).empty())return;
        value=p;
        int n=p.side;
        int id=0;
        while(id<count && forms[id].p!=p)++id;
        QSignalBlocker lock(choices);
        if(choices->count()>count)choices->removeItem(count);
        if(id==count)choices->addItem(QString("%1×%1    Свой узор").arg(n));
        choices->setCurrentIndex(id);
        for(int i=0;i<25;++i) {
            auto b=cells[i];
            b->setVisible(i<n*n);
            if(i>=n*n)continue;
            int step=135/n;
            b->setGeometry(i%n*step,i/n*step,step-3,step-3);
            b->setChecked(!(p.holes&(1u<<i)));
            b->setAccessibleName(QString("Ряд %1, столбец %2").arg(i/n+1).arg(i%n+1));
            b->setToolTip(b->isChecked()?"Вырезать ячейку":"Вернуть ячейку");
        }
        int active=n*n-std::popcount(p.holes);
        kept->setText(QString("%1 из %2").arg(active).arg(n*n));
        dimension->setText("D ≈ "+QString::number(std::log(active)/std::log(n),'f',3).replace('.',','));
        dimension->setToolTip(QString("Фрактальная размерность D = ln(%1) / ln(%2).").arg(active).arg(n));
    }
};
}

QWidget* patternPanel(std::function<void(Pattern)> changed) {
    return new Panel(std::move(changed));
}
void showPattern(QWidget* panel,Pattern pattern) {
    static_cast<Panel*>(panel)->load(pattern);
}

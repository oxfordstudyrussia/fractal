#include "color.h"
#include <QtWidgets>
#include <algorithm>

namespace {
const QString names[paletteCount]={"Полярная ночь","Янтарь","Лагуна","Орхидея",
                                    "Изумруд","Магма","Спектр","Графит"};

QString savePalette(const QString& path, const Colors& c) {
    QJsonArray stops;
    for(int i=0;i<stopCount;++i) stops.append(QColor(colorStop(c,i)).name().toUpper());
    QJsonObject obj{{"format","orbita-palette"},{"version",1},{"palette",c.palette},
                    {"phase",c.phase},{"repeats",c.repeats},{"saturation",c.saturation},
                    {"reverse",c.reverse},{"colors",stops}};
    auto data=QJsonDocument(obj).toJson();
    QSaveFile file(path);
    if(!file.open(QIODevice::WriteOnly) || file.write(data)!=data.size() || !file.commit())
        return "Не удалось сохранить файл. Проверьте доступ к папке и свободное место на диске.";
    return {};
}

QString loadPalette(const QString& path, Colors& result) {
    constexpr qint64 maxBytes=16*1024;
    QFile file(path);
    if(!QFileInfo(file).isFile() || !file.open(QIODevice::ReadOnly))
        return "Не удалось открыть файл.";
    auto bytes=file.read(maxBytes+1);
    if(bytes.size()>maxBytes) return "Файл палитры должен занимать не больше 16 КиБ.";
    if(!file.atEnd() || file.error()!=QFileDevice::NoError) return "Не удалось прочитать файл.";
    QJsonObject obj=QJsonDocument::fromJson(bytes).object();
    if(obj.value("format").toString()!="orbita-palette" || obj.value("version").toInt(-1)!=1)
        return "Выберите файл палитры «Орбиты» версии 1.";
    Colors c;
    c.palette=obj.value("palette").toInt(-1);
    c.phase=obj.value("phase").toInt(-1);
    c.repeats=obj.value("repeats").toInt(-1);
    c.saturation=obj.value("saturation").toInt(-1);
    c.reverse=obj.value("reverse").toBool();
    auto stops=obj.value("colors").toArray();
    if(c.palette<0 || c.palette>=paletteCount || c.phase<0 || c.phase>100 ||
       c.repeats<1 || c.repeats>8 || c.saturation<0 || c.saturation>150 ||
       !obj.value("reverse").isBool() || stops.size()!=stopCount)
        return "Не удалось загрузить палитру. Проверьте значения и количество цветов.";
    for(int i=0;i<stopCount;++i) {
        auto s=stops[i].toString();
        if(s.size()!=7 || !s.startsWith('#') || !QColor::isValidColorName(s))
            return QString("Цвет %1 должен быть в формате #RRGGBB.").arg(i+1);
        QRgb value=QColor(s).rgb();
        if(value!=colorStop(c,i)) c.edits[i]=value;
    }
    result=c;
    return {};
}

// A colour plane for saturation and value and a vertical hue slider.
class Picker : public QWidget {
    double hue=0,sat=0,value=0;
    bool inHue=false;
    QRectF plane() const {return QRectF(5,5,width()-40,height()-10);}
    QRectF strip() const {return QRectF(width()-23,5,18,height()-10);}
    void pick(QPointF point) {
        auto r=inHue?strip():plane();
        double t=std::clamp((point.y()-r.y())/r.height(),0.,1.);
        if(inHue) hue=t;
        else {
            sat=std::clamp((point.x()-r.x())/r.width(),0.,1.);
            value=1.-t;
        }
        update();
        onPick(QColor::fromHsvF(hue,sat,value));
    }
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        auto r=plane(), s=strip();
        QLinearGradient grad(r.topLeft(),r.topRight());
        grad.setColorAt(0,Qt::white);grad.setColorAt(1,QColor::fromHsvF(hue,1,1));
        p.fillRect(r,grad);
        QLinearGradient dark(r.topLeft(),r.bottomLeft());
        dark.setColorAt(0,Qt::transparent);dark.setColorAt(1,Qt::black);
        p.fillRect(r,dark);
        QLinearGradient tones(s.topLeft(),s.bottomLeft());
        for(int i=0;i<=6;++i) tones.setColorAt(i/6.,QColor::fromHsv(i%6*60,255,255));
        p.fillRect(s,tones);
        p.setRenderHint(QPainter::Antialiasing);
        for(auto pen:{QPen(Qt::black,3),QPen(Qt::white,1.5)}) {
            p.setPen(pen);
            p.drawEllipse(r.topLeft()+QPointF(r.width()*sat,r.height()*(1.-value)),4.,4.);
            p.drawRoundedRect(QRectF(s.x()-2,s.y()+s.height()*hue-2,s.width()+4,4),1,1);
        }
    }
    void mousePressEvent(QMouseEvent* e) override {
        if(e->button()!=Qt::LeftButton) return;
        inHue=e->position().x()>=strip().x()-5;
        pick(e->position());
    }
    void mouseMoveEvent(QMouseEvent* e) override {
        if(e->buttons()&Qt::LeftButton) pick(e->position());
    }
public:
    std::function<void(QColor)> onPick;
    Picker() {
        setMinimumSize(320,188);
        setCursor(Qt::CrossCursor);
        setToolTip("Справа выберите цветовой тон, слева — насыщенность и яркость.");
    }
    void setColor(QColor c) {
        if(c.hsvHueF()>=0) hue=c.hsvHueF();
        sat=c.hsvSaturationF();value=c.valueF();
        update();
    }
};

QRgb editStop(QWidget* parent,QRgb initial,int index) {
    QDialog dialog(parent);
    dialog.setWindowTitle(QString("Цвет %1 из %2").arg(index+1).arg(stopCount));
    dialog.setStyleSheet(R"(
        QDialog {background:#131a2c;}
        QLineEdit, QSpinBox {background:#1a2237;color:#eef3ff;selection-background-color:#406894;
            border:1px solid #36435e;border-radius:6px;padding:4px;font-size:14px;}
        QLineEdit:focus, QSpinBox:focus {border-color:#7dd9ff;}
    )");
    auto col=new QVBoxLayout(&dialog);
    auto picker=new Picker;col->addWidget(picker);
    auto triplet=new QHBoxLayout;col->addLayout(triplet);
    const QString channels[]={"R","G","B"};
    QSpinBox* rgb[3];
    for(int k=0;k<3;++k) {
        triplet->addWidget(new QLabel(channels[k]));
        rgb[k]=new QSpinBox;
        rgb[k]->setRange(0,255);
        rgb[k]->setButtonSymbols(QAbstractSpinBox::NoButtons);
        rgb[k]->setAlignment(Qt::AlignCenter);
        rgb[k]->setAccessibleName(channels[k]);
        triplet->addWidget(rgb[k],1);
    }
    auto row=new QHBoxLayout;col->addLayout(row);
    auto hex=new QLineEdit;hex->setAccessibleName("HEX");
    hex->setValidator(new QRegularExpressionValidator(QRegularExpression("#?[0-9a-fA-F]{6}"),hex));
    hex->setPlaceholderText("#RRGGBB");
    row->addWidget(new QLabel("HEX"));row->addWidget(hex,1);
    auto swatch=new QLabel;swatch->setFixedSize(90,27);
    swatch->setToolTip("Слева исходный цвет, справа новый");
    row->addWidget(swatch);

    auto actions=new QHBoxLayout;col->addLayout(actions);actions->addStretch();
    auto cancel=new QPushButton("Отмена"),ok=new QPushButton("Применить");
    actions->addWidget(cancel);actions->addWidget(ok);ok->setDefault(true);
    QObject::connect(cancel,&QPushButton::clicked,&dialog,&QDialog::reject);
    QObject::connect(ok,&QPushButton::clicked,&dialog,&QDialog::accept);

    QRgb selected=initial;
    auto sync=[&](QColor color,QWidget* source) {
        selected=color.rgb();
        if(source!=picker) picker->setColor(color);
        if(source!=hex) hex->setText(color.name().toUpper());
        int values[]={color.red(),color.green(),color.blue()};
        for(int k=0;k<3;++k) if(source!=rgb[k]) {
            QSignalBlocker lock(rgb[k]);rgb[k]->setValue(values[k]);
        }
        QPixmap sample(swatch->size());sample.fill(initial);
        QPainter painter(&sample);painter.fillRect(45,0,45,27,color);painter.end();
        swatch->setPixmap(sample);ok->setEnabled(true);
    };
    picker->onPick=[&](QColor c){sync(c,picker);};
    for(auto box:rgb) QObject::connect(box,&QSpinBox::valueChanged,&dialog,[&,box] {
        sync(QColor(rgb[0]->value(),rgb[1]->value(),rgb[2]->value()),box);
    });
    QObject::connect(hex,&QLineEdit::textEdited,&dialog,[&](QString s) {
        if(!hex->hasAcceptableInput()) {ok->setEnabled(false);return;}
        sync(QColor(s.startsWith('#')?s:"#"+s),hex);
    });
    sync(QColor(initial),nullptr);
    return dialog.exec()==QDialog::Accepted ? selected : initial;
}

QPixmap strip(const Colors& c,int w,int h) {
    QImage image(w,h,QImage::Format_RGB32);
    for(int x=0;x<w;++x) {
        QRgb color=ramp(c,(x+.5)/w);
        for(int y=0;y<h;++y) image.setPixel(x,y,color);
    }
    return QPixmap::fromImage(image);
}

class GradientCombo : public QComboBox {
    void wheelEvent(QWheelEvent* e) override {e->ignore();}
    void paintEvent(QPaintEvent* e) override {
        QComboBox::paintEvent(e);
        QPainter p(this);p.setRenderHint(QPainter::Antialiasing);
        p.setPen(QPen(QColor("#bac7e1"),1.6));
        p.translate(width()-17,height()*.5);
        p.drawPolyline(QPolygonF{{-4,-2},{0,2},{4,-2}});
    }
};

class Panel : public QWidget {
    std::function<void(Colors)> notify;
    Colors colors;
    std::array<Stops,paletteCount> edits{};
    GradientCombo* combo;
    QLabel* preview;
    QPushButton *chips[stopCount],*reverse;
    struct Control {QSlider* slider;QLabel* label;};
    Control shift,density,saturation;

    Control slider(QVBoxLayout* layout,QString name,int low,int high,QString hint) {
        auto line=new QHBoxLayout;layout->addLayout(line);
        auto label=new QLabel(name); label->setObjectName("minor");
        auto value=new QLabel;value->setObjectName("accent");
        auto range=new QSlider(Qt::Horizontal);range->setRange(low,high);range->setFixedHeight(19);
        range->setToolTip(hint);range->setAccessibleName(name);
        line->addWidget(label);line->addStretch();line->addWidget(value);
        layout->addWidget(range);
        connect(range,&QSlider::valueChanged,this,[this]{apply();});
        return {range,value};
    }
    void apply() {
        colors.phase=shift.slider->value();
        colors.repeats=density.slider->value();
        colors.saturation=saturation.slider->value();
        colors.reverse=reverse->isChecked();
        shift.label->setText(QString::number(colors.phase)+" %");
        density.label->setText("× "+QString::number(colors.repeats));
        saturation.label->setText(QString::number(colors.saturation)+" %");
        preview->setPixmap(strip(colors,512,16));
        if(notify && !signalsBlocked()) notify(colors);
    }
    void refreshItem(int index) {
        Colors defaults{index};defaults.edits=edits[index];
        combo->setItemIcon(index,QIcon(strip(defaults,104,26)));
        bool edited=edits[index]!=Stops{};
        combo->setItemText(index,names[index]+(edited?" *":""));
    }
    void choose(int index) {
        colors.palette=index;
        colors.edits=edits[index];
        refreshItem(index);
        for(int i=0;i<stopCount;++i) {
            auto name=QColor(colorStop(colors,i)).name().toUpper();
            chips[i]->setToolTip(QString("Изменить цвет %1  ·  %2").arg(i+1).arg(name));
            chips[i]->setStyleSheet("QPushButton {background:"+name+
                ";min-height:22px;border:1px solid #7582a1;border-radius:5px;padding:0;}"
                "QPushButton:hover, QPushButton:focus {border:2px solid white;}");
        }
        apply();
    }
    void restore(const Colors& c) {
        QSignalBlocker s(shift.slider),d(density.slider),a(saturation.slider),r(reverse),b(combo);
        shift.slider->setValue(c.phase);density.slider->setValue(c.repeats);
        saturation.slider->setValue(c.saturation);
        reverse->setChecked(c.reverse);combo->setCurrentIndex(c.palette);
        edits[c.palette]=c.edits;
        choose(c.palette);
    }
    void files(bool save) {
        QFileDialog dialog(this,save?"Сохранить палитру":"Открыть палитру",
                           QString(),"Палитра «Орбиты» (*.json)");
        dialog.setAcceptMode(save?QFileDialog::AcceptSave:QFileDialog::AcceptOpen);
        dialog.setFileMode(save?QFileDialog::AnyFile:QFileDialog::ExistingFile);
        if(save) {
            dialog.setDefaultSuffix("json");
            dialog.selectFile(names[colors.palette]+".json");
        }
        if(dialog.exec()!=QDialog::Accepted || dialog.selectedFiles().isEmpty()) return;
        QString path=dialog.selectedFiles().first();
        Colors incoming;
        auto error=save?savePalette(path,colors):loadPalette(path,incoming);
        if(!error.isEmpty()) QMessageBox::warning(this,"Палитра",error);
        else if(!save) restore(incoming);
    }
public:
    PaletteState state() const { return {colors,edits}; }
    void setState(const PaletteState& state) {
        QSignalBlocker silence(this);
        edits=state.edits;
        for(int i=0;i<paletteCount;++i) if(i!=state.colors.palette) refreshItem(i);
        restore(state.colors);
    }
    explicit Panel(std::function<void(Colors)> cb) {
        setSizePolicy(QSizePolicy::Expanding,QSizePolicy::Maximum);
        auto layout=new QVBoxLayout(this);layout->setContentsMargins(0,0,0,0);layout->setSpacing(5);
        auto heading=new QHBoxLayout;layout->addLayout(heading);
        auto title=new QLabel("Палитра");title->setObjectName("section");
        heading->addWidget(title);heading->addStretch();
        auto toggle=new QPushButton("Настроить  ▾");heading->addWidget(toggle);
        toggle->setCheckable(true);toggle->setCursor(Qt::PointingHandCursor);
        toggle->setStyleSheet("QPushButton {min-height:25px; padding:0 9px; font-size:13px; color:#9adeff;}");
        combo=new GradientCombo;combo->setIconSize({52,13});combo->setFixedHeight(36);
        combo->setAccessibleName("Палитра");combo->setCursor(Qt::PointingHandCursor);
        combo->setStyleSheet(R"(
            QComboBox {background:#1a2237;border:1px solid #394765;border-radius:8px;
                       padding:0 5px 0 9px;font-size:14px;}
            QComboBox:hover, QComboBox:focus {border-color:#7dd9ff;}
            QComboBox::drop-down {border:0px;width:21px;}
            QComboBox::down-arrow {image:none;}
            QComboBox QAbstractItemView {background:#1a2237; color:#eef3ff;
                selection-background-color:#335375;selection-color:white;outline:none;}
        )");
        combo->setItemDelegate(new QStyledItemDelegate(combo));
        for(int i=0;i<paletteCount;++i) {
            combo->addItem(QIcon(strip(Colors{i},104,26)),names[i]);
            combo->setItemData(i,QSize(190,32),Qt::SizeHintRole);
        }
        layout->addWidget(combo);
        preview=new QLabel;preview->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Fixed);
        preview->setScaledContents(true);preview->setFixedHeight(12);layout->addWidget(preview);
        shift=slider(layout,"Сдвиг цветов",0,100,"Сдвиг вдоль градиента. Полный оборот — 100 %.");

        auto detail=new QWidget;layout->addWidget(detail);detail->hide();
        auto extra=new QVBoxLayout(detail);extra->setContentsMargins(0,0,0,0);extra->setSpacing(5);
        density=slider(extra,"Повторы градиента",1,8,"Число повторений на том же участке цветовой шкалы.");
        saturation=slider(extra,"Насыщенность",0,150,"0 % — оттенки серого, 100 % — исходные цвета.");
        auto hint=new QLabel("Нажмите на цвет, чтобы изменить");
        hint->setObjectName("minor");extra->addWidget(hint);
        auto stops=new QHBoxLayout;stops->setSpacing(4);extra->addLayout(stops);
        for(int i=0;i<stopCount;++i) {
            auto b=chips[i]=new QPushButton;stops->addWidget(b,1);
            b->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Fixed);
            b->setAccessibleName(QString("Цвет %1").arg(i+1));
            b->setFixedHeight(26);b->setCursor(Qt::PointingHandCursor);
            connect(b,&QPushButton::clicked,this,[this,i]{
                int index=colors.palette;
                QRgb value=editStop(this,colorStop(colors,i),i);
                edits[index][i]=(value==colorStop(Colors{index},i)) ? 0 : value;
                choose(index);
            });
        }
        auto actions=new QHBoxLayout;extra->addLayout(actions);
        reverse=new QPushButton("Развернуть");reverse->setCheckable(true);
        reverse->setToolTip("Обратить порядок цветов в градиенте");
        auto clear=new QPushButton("Сбросить");
        clear->setToolTip("Вернуть исходные цвета выбранной палитры и сбросить настройки шкалы");
        for(auto b:{reverse,clear}) {b->setCursor(Qt::PointingHandCursor);actions->addWidget(b);}
        auto transfer=new QHBoxLayout;extra->addLayout(transfer);
        auto save=new QPushButton("Сохранить…"),open=new QPushButton("Открыть…");
        save->setToolTip("Сохранить цвета и настройки палитры в файл JSON");
        open->setToolTip("Загрузить цвета и настройки выбранной в файле палитры");
        for(auto b:{save,open}) {
            b->setStyleSheet("QPushButton {min-height:26px; padding:0 8px; font-size:13px;}");
            b->setCursor(Qt::PointingHandCursor);transfer->addWidget(b);
        }
        connect(save,&QPushButton::clicked,this,[this]{files(true);});
        connect(open,&QPushButton::clicked,this,[this]{files(false);});
        connect(toggle,&QPushButton::toggled,this,[=](bool show){
            detail->setVisible(show);toggle->setText(show?"Свернуть  ▴":"Настроить  ▾");
        });
        connect(clear,&QPushButton::clicked,this,[this]{restore(Colors{colors.palette});});
        connect(reverse,&QPushButton::toggled,this,[this]{apply();});
        connect(combo,&QComboBox::currentIndexChanged,this,[this](int i){choose(i);});
        restore(Colors{});
        notify=std::move(cb);
    }
};
}

QWidget* palettePanel(std::function<void(Colors)> callback) {
    return new Panel(std::move(callback));
}

PaletteState paletteState(QWidget* panel) { return static_cast<Panel*>(panel)->state(); }
void showPalette(QWidget* panel,const PaletteState& state) { static_cast<Panel*>(panel)->setState(state); }

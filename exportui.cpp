#include "exportui.h"
#include <QtWidgets>
#include <algorithm>

namespace {
QString dimensions(QSize size) {
    return QString("%1 × %2").arg(size.width()).arg(size.height());
}

class Framing : public QWidget {
    QImage image;
    QSize target;
    QRect content;
public:
    explicit Framing(const QImage& original) {
        image = (original.width()>1100 || original.height()>1100)
            ? original.scaled(1100,1100,Qt::KeepAspectRatio,Qt::SmoothTransformation) : original;
        setAccessibleName("Предпросмотр кадрирования");
        setMinimumSize(244,158);
    }
    void layoutImage(QSize fileSize, QRect pictureRect) {
        target=fileSize;
        content=pictureRect;
        update();
    }
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        p.setPen(Qt::NoPen);p.setBrush(QColor("#1c263c"));
        p.drawRoundedRect(QRectF(rect()),9,9);
        if(target.isEmpty())return;
        p.setRenderHint(QPainter::Antialiasing,false);
        p.setRenderHint(QPainter::SmoothPixmapTransform);
        double scale=std::min((width()-24.)/target.width(),(height()-24.)/target.height());
        QSizeF scaled=QSizeF(target)*scale;
        QRectF file({(width()-scaled.width())/2,(height()-scaled.height())/2},scaled);
        QRectF frame(file.topLeft()+QPointF(content.topLeft())*scale,QSizeF(content.size())*scale);
        p.fillRect(file.adjusted(-1,-1,1,1),QColor("#7185a8"));
        p.fillRect(file,QColor::fromRgb(exportMatte));
        if(!image.isNull())p.drawImage(frame,image);
    }
};

QString margins(QSize target,QRect content) {
    if(content.size()==target)return "Без полей · весь кадр";
    bool sides=content.width()<target.width();
    int first=sides?content.left():content.top();
    int second=sides?target.width()-content.right()-1:target.height()-content.bottom()-1;
    QString a=sides?"слева":"сверху", b=sides?"справа":"снизу";
    if(first==second)
        return QString("Поля %1 и %2 по %3 пикс.").arg(a,b).arg(first);
    if(!first)return QString("Поле %1 — %2 пикс.").arg(b).arg(second);
    return QString("Поле %1 — %2 пикс., %3 — %4 пикс.").arg(a).arg(first).arg(b).arg(second);
}

QString destination(QWidget* parent,const ExportOptions& o) {
    const QString ext=o.jpeg?"jpg":"png";
    QFileInfo info(o.path);
    auto stem=info.fileName();
    auto suffix=info.suffix().toLower();
    if(suffix=="jpg"||suffix=="jpeg"||suffix=="png")stem=info.completeBaseName();
    if(stem.isEmpty())stem="Фрактал";
    QFileDialog file(parent,"Сохранить изображение");
    file.setAcceptMode(QFileDialog::AcceptSave);
    file.setFileMode(QFileDialog::AnyFile);
    file.setNameFilter(o.jpeg?"JPEG (*.jpg *.jpeg)":"PNG (*.png)");
    file.setDefaultSuffix(ext);
    file.selectFile(info.dir().filePath(stem+"."+ext));
    // Keep the system overwrite prompt. Never change the path after it has
    // been confirmed, since that could silently replace a different file.
    while(file.exec()==QDialog::Accepted) {
        auto name=file.selectedFiles().value(0);
        auto actual=QFileInfo(name).suffix().toLower();
        if(actual==ext || (o.jpeg&&actual=="jpeg"))return name;
        QMessageBox::warning(parent,"Расширение файла",o.jpeg
            ? "Для JPEG укажите расширение .jpg или .jpeg." : "Для PNG укажите расширение .png.");
    }
    return {};
}
}

bool exportDialog(QWidget* parent,const Scene& scene,const QImage& image,ExportOptions& options) {
    const QSize source=scene.pixels;
    if(source.isEmpty())return false;
    auto result=options;
    if(result.size.isEmpty())result.size={3840,2160};
    QDialog d(parent);d.setWindowTitle("Экспорт изображения");
    d.resize(798,458);
    d.setStyleSheet(R"(
        QSpinBox {background:#1a2237; border:1px solid #394765; border-radius:6px;
                  padding:4px 6px; selection-background-color:#30537b;}
        QSpinBox:focus {border-color:#7dd9ff;}
        QSpinBox:disabled, QLabel:disabled {color:#8090ac;}
        QSlider::sub-page:horizontal:disabled, QSlider::handle:horizontal:disabled {background:#53617e;}
        QPushButton#exportApply:enabled {background:#8cdcff; color:#111b2d;
                                        border-color:#8cdcff; font-weight:600;}
        QPushButton#exportApply:hover:enabled {background:#beeaff;}
        QComboBox:focus {border-color:#7dd9ff;}
    )");
    auto root=new QVBoxLayout(&d);root->setContentsMargins(20,18,20,18);root->setSpacing(14);
    auto columns=new QHBoxLayout;columns->setSpacing(23);root->addLayout(columns,1);
    auto left=new QVBoxLayout;left->setSpacing(8);columns->addLayout(left,1);
    auto label=[](QString text,QString kind="minor") {
        auto l=new QLabel(text);l->setObjectName(kind);l->setTextFormat(Qt::PlainText);return l;
    };
    left->addWidget(label("Кадрирование","section"));
    auto preview=new Framing(image);left->addWidget(preview,1);
    auto area=label({},"accent"), padding=label({});
    left->addWidget(area);padding->setWordWrap(true);left->addWidget(padding);
    auto help=label("Здесь видны границы кадра. Детализация и сглаживание применятся при экспорте.");
    help->setWordWrap(true);left->addWidget(help);

    auto right=new QVBoxLayout;right->setSpacing(8);columns->addLayout(right,1);
    auto combo=[](QString name,QStringList labels) {
        auto c=new QComboBox;c->setAccessibleName(name);c->addItems(labels);return c;
    };
    auto spin=[](QString name,int high,int value) {
        auto box=new QSpinBox;box->setRange(1,high);box->setValue(value);
        box->setKeyboardTracking(false);box->setAccessibleName(name);return box;
    };
    right->addWidget(label("Разрешение","section"));
    auto size=combo("Разрешение",{});
    auto preset=[&](QString name,QSize px) {size->addItem(name+"   ·   "+dimensions(px),px);};
    preset("Текущий кадр",source);preset("Full HD",{1920,1080});preset("QHD",{2560,1440});
    preset("4K UHD",{3840,2160});preset("8K UHD",{7680,4320});
    size->addItem("Свой размер");right->addWidget(size);
    auto wh=new QHBoxLayout;right->addLayout(wh);
    auto w=spin("Ширина",maxExportSide,result.size.width());
    auto h=spin("Высота",maxExportSide,result.size.height());
    for(auto axis:{w,h}) {
        if(axis==h)wh->addWidget(label("×"));
        auto caption=label(axis->accessibleName());caption->setBuddy(axis);wh->addWidget(caption);
        wh->addWidget(axis,1);
    }
    auto linked=new QCheckBox("Размер по пропорциям исходного кадра");
    linked->setToolTip("При изменении одной стороны другая подбирается автоматически.");
    right->addWidget(linked);
    right->addSpacing(4);right->addWidget(label("Качество изображения","section"));
    auto fields=new QGridLayout;fields->setVerticalSpacing(7);fields->setColumnStretch(1,1);
    right->addLayout(fields);
    auto add=[&](int index,QString text,QWidget* control) {
        auto l=label(text);fields->addWidget(l,index,0);fields->addWidget(control,index,1);
        l->setBuddy(control);return l;
    };
    QSpinBox* limit=nullptr;
    QComboBox* detail=nullptr;
    if(scene.view.carpet) {
        detail=combo("Детализация узора",{"Полная","Средняя","Низкая"});
        detail->setCurrentIndex(result.patternDetail==4?2:result.patternDetail==2?1:0);
        detail->setToolTip("При снижении детализации самые мелкие клетки исчезают.");
        add(0,"Детализация",detail);
    } else {
        limit=spin("Лимит итераций",4096,scene.view.limit);limit->setSingleStep(64);
        limit->setSuffix(" шаг.");
        limit->setToolTip("Лимит итераций для экспорта. Больше шагов помогает различить мелкие детали границы.");
        add(0,"Детализация",limit);
    }
    auto aa=combo("Сглаживание",{"Без сглаживания","2 × 2   ·   4 точки","3 × 3   ·   9 точек","4 × 4   ·   16 точек"});
    aa->setCurrentIndex(std::clamp(result.samples,1,4)-1);
    aa->setToolTip("Цвет пикселя усредняется по нескольким точкам. Чем их больше, тем дольше расчёт.");
    add(1,"Сглаживание",aa);
    auto format=combo("Формат",{"PNG   ·   без потерь","JPEG   ·   с потерями"});
    format->setCurrentIndex(result.jpeg?1:0);add(2,"Формат файла",format);
    auto quality=spin("Качество JPEG",100,result.quality);
    auto slider=new QSlider(Qt::Horizontal);slider->setRange(1,100);
    slider->setValue(quality->value());slider->setAccessibleName("Качество JPEG");
    auto controls=new QWidget;auto qr=new QHBoxLayout(controls);qr->setContentsMargins(0,0,0,0);
    qr->addWidget(slider,1);qr->addWidget(quality);controls->setFocusProxy(quality);
    controls->setToolTip("От 1 до 100. Чем выше значение, тем меньше потери при сжатии JPEG.");
    auto qualityLabel=add(3,"Качество JPEG",controls);
    right->addStretch();
    auto actions=new QHBoxLayout;root->addLayout(actions);
    auto message=label({});message->setWordWrap(true);actions->addWidget(message,1);
    auto cancel=new QPushButton("Отмена");actions->addWidget(cancel);
    auto save=new QPushButton("Экспортировать…");save->setObjectName("exportApply");
    actions->addWidget(save);save->setDefault(true);

    auto refresh=[&] {
        result.size={w->value(),h->value()};
        result.limit=limit?limit->value():scene.view.limit;
        result.patternDetail=detail?1<<detail->currentIndex():1;
        result.quality=quality->value();result.samples=aa->currentIndex()+1;
        result.jpeg=format->currentIndex()==1;
        controls->setEnabled(result.jpeg);qualityLabel->setEnabled(result.jpeg);
        QRect frame=exportRect(source,result.size);
        preview->layoutImage(result.size,frame);
        area->setText("Изображение   "+dimensions(frame.size())+" пикс.");
        padding->setText(margins(result.size,frame));
        QString error=exportError(source,result);
        save->setEnabled(error.isEmpty());
        message->setStyleSheet(error.isEmpty()?"color:#b0bfdc;":"color:#ffa88c;");
        auto mp=QLocale(QLocale::Russian).toString(double(w->value())*h->value()/1e6,'g',3);
        message->setText(error.isEmpty() ? "Файл   "+dimensions(result.size)+" пикс.   ·   "+mp+" Мп" : error);
    };
    auto syncSize=[&](QSize px,bool fromPreset) {
        QSignalBlocker bw(w),bh(h),bc(size),bl(linked);
        w->setValue(px.width());h->setValue(px.height());
        if(fromPreset)linked->setChecked(exportRect(source,px).size()==px);
        int id=size->findData(px);
        size->setCurrentIndex(id<0?size->count()-1:id);
        refresh();
    };
    auto edit=[&](bool horizontal) {
        QSize px(w->value(),h->value());
        if(linked->isChecked()) {
            double ratio=double(source.width())/source.height();
            if(horizontal)px.setHeight(std::max(1,qRound(px.width()/ratio)));
            else px.setWidth(std::max(1,qRound(px.height()*ratio)));
            if(px.width()>maxExportSide || px.height()>maxExportSide)
                px=exportRect(source,{maxExportSide,maxExportSide}).size();
        }
        syncSize(px,false);
    };
    QObject::connect(size,&QComboBox::currentIndexChanged,&d,[&] {
        if(size->currentData().isValid())syncSize(size->currentData().toSize(),true);
        else {w->setFocus();w->selectAll();}
    });
    QObject::connect(w,&QSpinBox::valueChanged,&d,[&]{edit(true);});
    QObject::connect(h,&QSpinBox::valueChanged,&d,[&]{edit(false);});
    QObject::connect(linked,&QCheckBox::toggled,&d,[&](bool checked){
        if(checked)syncSize(exportRect(source,{w->value(),h->value()}).size(),false);
    });
    for(auto c:{aa,format,detail})if(c)QObject::connect(c,&QComboBox::currentIndexChanged,&d,refresh);
    if(limit)QObject::connect(limit,&QSpinBox::valueChanged,&d,refresh);
    QObject::connect(slider,&QSlider::valueChanged,quality,&QSpinBox::setValue);
    QObject::connect(quality,&QSpinBox::valueChanged,slider,&QSlider::setValue);
    QObject::connect(quality,&QSpinBox::valueChanged,&d,refresh);
    QObject::connect(cancel,&QPushButton::clicked,&d,&QDialog::reject);
    QObject::connect(save,&QPushButton::clicked,&d,[&] {
        for(auto box:{w,h,quality,limit})if(box)box->interpretText();
        refresh();if(!save->isEnabled())return;
        QString path=destination(&d,result);
        if(!path.isEmpty()){result.path=path;d.accept();}
    });
    syncSize(result.size,true);
    if(d.exec()!=QDialog::Accepted)return false;
    options=result;
    return true;
}

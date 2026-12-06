#pragma once
#include "exportui.h"
#include "workspace.h"
#include <future>

// The modal window stays responsive. Both Esc and closing it request
// cancellation. The worker exits before the window's state is destroyed.
class ExportProgress : public QDialog {
    std::atomic<bool> abort{false};
    std::atomic<int> percent{0};
    QPushButton* stop;
    QLabel* status;
    void reject() override {
        abort=true;
        stop->setEnabled(false);
        status->setText("Останавливаем экспорт…");
    }
public:
    explicit ExportProgress(QWidget* parent):QDialog(parent){}
    ExportResult run(Canvas& canvas,Gpu& gpu,const Scene& src,ColorRange range,const ExportOptions& opts) {
        setWindowTitle("Экспорт изображения");setMinimumWidth(372);
        auto box=new QVBoxLayout(this);
        box->setContentsMargins(18,16,18,18);box->setSpacing(12);
        auto title=new QLabel(QString("%1   ·   %2 × %3").arg(opts.jpeg?"JPEG":"PNG")
                              .arg(opts.size.width()).arg(opts.size.height()));
        title->setObjectName("title");box->addWidget(title);
        status=new QLabel(Canvas::cpu(src.view)?"Расчёт на процессоре…":"Расчёт на видеокарте…");
        box->addWidget(status);
        auto bar=new QProgressBar;box->addWidget(bar);bar->setValue(0);
        bar->setStyleSheet("QProgressBar{background:#182239;border:1px solid #374666;"
                           "border-radius:6px;text-align:center;height:22px;}"
                           "QProgressBar::chunk{background:#296c88;border-radius:5px;}");
        stop=new QPushButton("Остановить");box->addWidget(stop,0,Qt::AlignRight);
        connect(stop,&QPushButton::clicked,this,&ExportProgress::reject);
        auto task=std::make_shared<std::packaged_task<ExportResult()>>([&] {
            return exportImage(gpu,src,range,opts,[this]{return abort.load();},[this](int p){percent=p;});
        });
        auto result=task->get_future();
        QTimer poll;
        connect(&poll,&QTimer::timeout,this,[&]{
            int n=percent;
            bar->setValue(n);
            if(n>=95&&!abort)status->setText("Запись файла…");
            if(result.wait_for(std::chrono::seconds(0))==std::future_status::ready)accept();
        });
        canvas.queue([task]{(*task)();});
        poll.start(40);
        if(exec()!=QDialog::Accepted)abort=true;
        return result.get();
    }
};

inline void startExport(Workspace& window,Canvas& canvas,Gpu& gpu,ExportOptions& last) {
    auto source=window.scene();
    auto image=canvas.result();
    if(image.isNull()) {
        QMessageBox::information(&window,"Экспорт изображения",
             "Дождитесь детального кадра. Если расчёт приостановлен, нажмите Esc для продолжения.");
        return;
    }
    const auto range=canvas.colorRange();
    ExportOptions o=last;
    if(o.size.isEmpty()){o.size={3840,2160};o.samples=2;}
    o.limit=source.view.limit;
    auto dir=o.path.isEmpty()?QFileInfo(window.projectPath()).absolutePath():QFileInfo(o.path).absolutePath();
    if(o.path.isEmpty()&&window.projectPath().isEmpty())
        dir=QStandardPaths::writableLocation(QStandardPaths::PicturesLocation);
    if(!QDir(dir).exists())dir=QDir::homePath();
    QString name=window.projectPath().isEmpty()?"Фрактал":QFileInfo(window.projectPath()).completeBaseName();
    o.path=QDir(dir).filePath(name+(o.jpeg?".jpg":".png"));
    if(!exportDialog(&window,source,image,o))return;
    last=o;
    ExportProgress dialog(&window);
    auto result=dialog.run(canvas,gpu,source,range,o);
    if(result.cancelled)return;
    QMessageBox notice(&window);notice.setTextFormat(Qt::PlainText);
    notice.setWindowTitle("Экспорт изображения");
    if(!result.error.isEmpty()){
        notice.setIcon(QMessageBox::Warning);notice.setText(result.error);notice.exec();return;
    }
    notice.setText("Изображение сохранено");
    QString info=QDir::toNativeSeparators(o.path)+"\n\n"+
        QString("%1 × %2   ·   %3").arg(o.size.width()).arg(o.size.height())
            .arg(QLocale(QLocale::Russian).formattedDataSize(QFileInfo(o.path).size()));
    if(result.invalid)info+="\nТочки с неопределённым значением формулы отмечены розовым.";
    notice.setInformativeText(info);
    auto folder=notice.addButton("Открыть папку",QMessageBox::ActionRole);
    auto done=notice.addButton("Готово",QMessageBox::AcceptRole);
    notice.setDefaultButton(done);notice.setEscapeButton(done);
    notice.exec();
    if(notice.clickedButton()==folder)
        QDesktopServices::openUrl(QUrl::fromLocalFile(QFileInfo(o.path).absolutePath()));
}

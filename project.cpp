#include "project.h"
#include "formula.h"
#include "pattern.h"
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSet>
#include <charconv>
#include <cmath>
#include <mpfr.h>

namespace {
constexpr int maxBookmarks=128;
constexpr qint64 maxBytes=2*1024*1024;

struct Invalid { QString error; };
void require(bool ok,const char* error) {
    if(!ok) throw Invalid{QString::fromUtf8(error)};
}

int integer(const QJsonObject& o,const char* field,int min,int max) {
    int n=o.value(field).toInt(min-1);
    if(n<min || n>max) throw Invalid{QString("Недопустимое значение поля «%1».").arg(field)};
    return n;
}

QString text(const QJsonObject& o,const char* field,int max) {
    QString s=o.value(field).toString();
    if(s.isEmpty() || s.size()>max || !s.isValidUtf16() || s.contains(QChar::Null))
        throw Invalid{QString("Недопустимое значение поля «%1».").arg(field)};
    return s;
}

QString readName(const QJsonObject& o) {
    auto name=text(o,"name",64);
    require(name==name.trimmed(),"Проверьте пробелы по краям названия.");
    for(QChar c:name)
        require(c.category()!=QChar::Other_Control,"Недопустимый символ в названии.");
    return name;
}

// Text preserves signed zero and the exact double, independent of JSON number formatting.
QString param(double d) {
    char buf[32];
    auto r=std::to_chars(buf,buf+sizeof(buf),d);
    require(r.ec==std::errc{},"Не удалось записать параметр формулы.");
    return QString::fromLatin1(buf,r.ptr-buf);
}

double readParam(const QJsonObject& o,const char* key) {
    std::string s=text(o,key,32).toStdString();
    double d{};
    auto r=std::from_chars(s.data(),s.data()+s.size(),d);
    require(r.ec==std::errc{} && r.ptr==s.data()+s.size() && std::isfinite(d) && std::abs(d)<=1e6,
            "Недопустимый параметр формулы.");
    return d;
}

QJsonObject encodeView(const View& v) {
    const Formula& f=v.formula;
    return {{"mode",v.carpet ? "geometry" : "formula"},
            {"re",QString::fromStdString(v.re)}, {"im",QString::fromStdString(v.im)},
            {"width",QString::fromStdString(v.width)}, {"limit",v.limit},
            {"formula",QJsonObject{{"name",QString::fromStdString(f.name)},
                                   {"initial",QString::fromStdString(f.initial)},
                                   {"step",QString::fromStdString(f.step)},
                                   {"stop",QString::fromStdString(f.stop)},
                                   {"a",param(f.a)},{"b",param(f.b)}}},
            {"pattern",QJsonObject{{"side",v.pattern.side},{"holes",qint64(v.pattern.holes)}}}};
}

// Keep the decimal spelling verbatim. A JSON number cannot retain 222 significant
// digits or a carpet width outside the exponent range of double.
void readCamera(const QJsonObject& o,View& v) {
    static const QRegularExpression decimal(R"(\A-?[0-9]+(?:\.[0-9]+)?(?:e[+-]?[0-9]{1,8})?\z)");
    struct Real {
        mpfr_t n;
        Real(){mpfr_init2(n,768);}
        ~Real(){mpfr_clear(n);}
    } width,coord;
    auto parse=[&](const char* key,Real& real) {
        auto s=text(o,key,256);
        require(decimal.match(s).hasMatch(),"Проверьте запись координат и ширины кадра.");
        auto value=s.toStdString();
        require(mpfr_set_str(real.n,value.c_str(),10,MPFR_RNDN)==0 && mpfr_number_p(real.n),
                "Координаты или ширина кадра вне допустимого диапазона.");
        return value;
    };
    v.width=parse("width",width);
    require(mpfr_sgn(width.n)>0,"Ширина кадра должна быть положительной.");
    if(!v.carpet) {
        double w=mpfr_get_d(width.n,MPFR_RNDN);
        require(w>=5e-60 && w<=5e60,"Масштаб выходит за пределы режима формул.");
    }
    for(const char* axis:{"re","im"}) {
        auto s=parse(axis,coord);
        (axis[0]=='r' ? v.re : v.im)=s;
        if(v.carpet) {
            mpfr_div(coord.n,coord.n,width.n,MPFR_RNDN);
            require(std::abs(mpfr_get_d(coord.n,MPFR_RNDN))<=1e200,
                    "Точности недостаточно для восстановления центра узора.");
        } else {
            double d{};
            auto r=std::from_chars(s.data(),s.data()+s.size(),d);
            require(r.ec==std::errc{} && std::isfinite(d) && std::abs(d)<=1e100,
                    "Координаты выходят за пределы режима формул.");
        }
    }
}

View decodeView(const QJsonObject& o) {
    View v;
    auto mode=o.value("mode").toString();
    require(mode=="formula" || mode=="geometry","Неизвестный режим фрактала.");
    v.carpet=(mode=="geometry");
    readCamera(o,v);
    v.limit=integer(o,"limit",128,4096);
    require(v.limit%128==0,"Лимит итераций должен быть кратен 128.");
    auto f=o.value("formula").toObject();
    v.formula={readName(f).toStdString(),text(f,"initial",512).toStdString(),
               text(f,"step",512).toStdString(),text(f,"stop",512).toStdString(),
               readParam(f,"a"),readParam(f,"b")};
    auto error=formulaError(v.formula);
    if(!error.empty())throw Invalid{QString::fromStdString(error)};
    auto p=o.value("pattern").toObject();
    v.pattern={integer(p,"side",3,5),uint32_t(integer(p,"holes",1,(1<<25)-1))};
    error=patternError(v.pattern);
    if(!error.empty())throw Invalid{QString::fromStdString(error)};
    return v;
}

QJsonObject encodeScene(const Scene& s) {
    const auto& c=s.palette.colors;
    QJsonArray edits;
    for(const Stops& gradient:s.palette.edits) {
        QJsonArray stops;
        for(QRgb color:gradient) {
            if(color) stops.append(QColor(color).name().toUpper());
            else stops.append(QJsonValue::Null); // inherit this preset colour
        }
        edits.append(stops);
    }
    return {{"view",encodeView(s.view)},
            {"pixels",QJsonObject{{"width",s.pixels.width()},{"height",s.pixels.height()}}},
            {"palette",QJsonObject{{"index",c.palette},{"phase",c.phase},{"repeats",c.repeats},
                                   {"saturation",c.saturation},{"reverse",c.reverse},{"edits",edits}}}};
}

Scene decodeScene(const QJsonObject& o) {
    Scene s;
    s.view=decodeView(o.value("view").toObject());
    auto size=o.value("pixels").toObject();
    s.pixels={integer(size,"width",1,8192),integer(size,"height",1,8192)};
    require(s.pixels.width()*s.pixels.height()<=16777216,"Слишком большое разрешение кадра.");
    auto p=o.value("palette").toObject();
    auto& c=s.palette.colors;
    c.palette=integer(p,"index",0,paletteCount-1);
    c.phase=integer(p,"phase",0,100);
    c.repeats=integer(p,"repeats",1,8);
    c.saturation=integer(p,"saturation",0,150);
    require(p.value("reverse").isBool(),"Проверьте направление градиента.");
    c.reverse=p.value("reverse").toBool();
    auto edits=p.value("edits").toArray();
    require(edits.size()==paletteCount,"Неверное количество палитр.");
    for(int i=0;i<paletteCount;++i) {
        auto gradient=edits[i].toArray();
        require(gradient.size()==stopCount,"Неверное количество цветов градиента.");
        for(int j=0;j<stopCount;++j) {
            if(gradient[j].isNull())continue;
            QString hex=gradient[j].toString();
            require(hex.size()==7 && hex.startsWith('#') && QColor::isValidColorName(hex),
                    "Цвет должен иметь вид #RRGGBB.");
            s.palette.edits[i][j]=QColor(hex).rgb();
        }
    }
    c.edits=s.palette.edits[c.palette];
    return s;
}

Project decode(const QJsonObject& o) {
    require(o.value("format").toString()=="orbita-project","Выберите проект «Орбиты».");
    require(o.value("version").toInt()==1,"Эта версия формата проекта не поддерживается.");
    Project result;
    result.current=decodeScene(o.value("current").toObject());
    result.other=decodeView(o.value("other").toObject());
    require(result.current.view.carpet!=result.other.carpet,"В проекте должны быть оба режима фрактала.");
    auto marks=o.value("bookmarks");
    require(marks.isArray() && marks.toArray().size()<=maxBookmarks,"Проверьте список закладок.");
    QSet<QString> used;
    for(auto entry:marks.toArray()) {
        auto mark=entry.toObject();
        QString name=readName(mark);
        require(!used.contains(name),"Названия закладок должны быть уникальными.");
        result.bookmarks.push_back({name,decodeScene(mark.value("scene").toObject())});
        used.insert(name);
    }
    return result;
}
} // namespace

QString saveProject(const QString& path,const Project& project) {
    try {
        require(project.bookmarks.size()<=maxBookmarks,"Допустимо не больше 128 закладок.");
        QJsonArray bookmarks;
        for(const auto& mark:project.bookmarks)
            bookmarks.append(QJsonObject{{"name",mark.name},{"scene",encodeScene(mark.scene)}});
        QJsonObject root{{"format","orbita-project"},{"version",1},{"current",encodeScene(project.current)},
                         {"other",encodeView(project.other)},{"bookmarks",bookmarks}};
        auto data=QJsonDocument(root).toJson();
        require(data.size()<=maxBytes,"Проект превышает допустимый размер файла.");
        // Validate exactly the bytes that will be written before touching the old file.
        require(decode(QJsonDocument::fromJson(data).object())==project,
                "Не удалось сохранить настройки проекта без изменений.");
        QSaveFile file(path);
        if(!file.open(QIODevice::WriteOnly) || file.write(data)!=data.size() || !file.commit())
            return "Не удалось записать проект. " + file.errorString();
    } catch(const Invalid& invalid) {return invalid.error;}
    return {};
}

QString loadProject(const QString& path,Project& project) {
    QFile file(path);
    if(!QFileInfo(file).isFile() || !file.open(QIODevice::ReadOnly))return "Не удалось открыть проект.";
    auto data=file.read(maxBytes+1);
    if(data.size()>maxBytes)return "Файл проекта должен занимать не больше 2 МиБ.";
    if(file.error()!=QFileDevice::NoError || !file.atEnd())return "Не удалось прочитать проект.";
    auto doc=QJsonDocument::fromJson(data);
    if(!doc.isObject())return "Повреждён файл проекта.";
    try {project=decode(doc.object());}
    catch(const Invalid& invalid) {return invalid.error;}
    return {};
}

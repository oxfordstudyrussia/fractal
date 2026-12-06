#include "core.h"
#include <QApplication>
#include <QMessageBox>
#include <QFile>
#include <clocale>
#include <stdexcept>
#include <iostream>
int benchmark(Gpu&);
int exportTests(Gpu&);
int traceCheck(Gpu&);
int explore(Gpu&);
int main(int argc, char **argv) {
    bool exportTest=argc>1&&std::string(argv[1])=="--export-test";
    bool traceTest=argc>1&&std::string(argv[1])=="--trace-test";
    bool testing = exportTest || traceTest || (argc>1 && std::string(argv[1])=="--benchmark");
    std::unique_ptr<QCoreApplication> app;
    if (testing) app=std::make_unique<QCoreApplication>(argc,argv);
    else app=std::make_unique<QApplication>(argc,argv);
    std::setlocale(LC_NUMERIC,"C");
    try {
        QFile file(app->applicationDirPath()+"/studio5.spv");
        if(!file.open(QIODevice::ReadOnly) || file.size()%4)
            throw std::runtime_error("Не удалось прочитать studio5.spv");
        std::vector<uint32_t> shader(file.size()/4);
        if(file.read(reinterpret_cast<char*>(shader.data()),file.size())!=file.size())
            throw std::runtime_error("Ошибка чтения studio5.spv");
        file.close();
        Gpu gpu(shader);
        if(traceTest)return traceCheck(gpu);
        if(exportTest)return exportTests(gpu);
        return testing ? benchmark(gpu) : explore(gpu);
    } catch (const std::exception& e) {
        if(testing) std::cerr << e.what() << std::endl;
        else QMessageBox::critical(nullptr,"Орбита",QString::fromUtf8(e.what()));
        return 1;
    }
}

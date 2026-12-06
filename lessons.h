#pragma once
#include "core.h"

class QWidget;

QWidget* lessonTab(std::function<void(Formula,std::string,std::string)> demonstrate);
bool lessonTest(); // Requires QApplication.

#pragma once
#include "core.h"
#include <QString>

class QWidget;

// --motion-test only. painted() observes Canvas::paintEvent on the UI thread.
class MotionTest {
    struct Impl;
    std::unique_ptr<Impl> impl;
public:
    MotionTest(QWidget* canvas, std::function<void(View)> select, std::function<View()> view,
               std::function<void()> undo, QString gpuName);
    ~MotionTest();
    void start();
    void painted(const View& displayed, bool full, int imageId, double coverage);
};

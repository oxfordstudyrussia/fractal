#pragma once
#include <QPointF>
#include <optional>
class Canvas;
void study(Canvas&,std::optional<QPointF> pos={});
bool studyTest(Canvas&);

#pragma once
#include "core.h"

// Expressions are bounded mathematical data. They cannot execute host code.
// The stop expression is tested AFTER an iteration, with both z and zprev.
std::string formulaError(const Formula& f);
bool mandelbrot(const Formula& f);
bool formulaDeep(const View& v);
Frame formulaRender(const View& v, int w, int h,
                    const std::function<bool()>& cancel = {});
// Rows of the original w × h sample grid, as in Gpu::renderBand.
Frame formulaBand(const View& v,int w,int h,int firstRow,int rows,
                  const std::function<bool()>& cancel = {},double yFactor=1.0);

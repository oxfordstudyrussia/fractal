#pragma once
#include "export.h"

// Geometry is previewed using the current frame; the selected detail and
// supersampling settings are applied by exportImage after confirmation.
bool exportDialog(QWidget* parent, const Scene& scene, const QImage& preview, ExportOptions& options);

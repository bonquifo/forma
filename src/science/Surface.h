// Derived molecular geometry: Gaussian molecular surface and protein ribbons.
#pragma once
#include "Volume.h"
#include "core/Structure.h"
#include <QString>

namespace forma {

/// Smooth Gaussian molecular surface (an approximation of the solvent-excluded surface,
/// not an analytical SES). Grid spacing in Å.
Mesh gaussianSurface(const Structure& s, double spacing = 0.45, double blobbiness = 2.0, QString* note = nullptr);

/// Cartoon ribbon through Cα atoms of each chain (PDB structures). Empty with *why when unsuitable.
Mesh proteinRibbon(const Structure& s, QString* why = nullptr);

/// Triangulated sphere / cylinder primitives (used for GLB export and the path tracer previews).
Mesh icosphere(int subdivisions);

} // namespace forma

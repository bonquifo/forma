// glTF 2.0 binary (GLB) export of the visible scene geometry.
#pragma once
#include "core/Document.h"
#include <QByteArray>
#include <QString>
#include <QStringList>

namespace forma {

struct GlbOptions {
    bool visibleOnly = true;
    int sphereDetail = -1;        // icosphere subdivisions; -1 = automatic by atom count
    int cylinderSegments = 16;
    double orbitalIsovalue = -1;  // a0^-3/2; -1 = use each orbital's isovalue
};

struct GlbResult {
    QByteArray data;
    QStringList warnings;
    QString error;
    int meshes = 0;
    size_t triangles = 0;
    bool ok() const { return error.isEmpty(); }
};

/// Scene units are Å (1 glTF unit = 1 Å; recorded in asset.extras) and +Z (FORMA up)
/// is mapped to glTF +Y.
GlbResult exportGlb(const Document& doc, const GlbOptions& opt = {});

} // namespace forma

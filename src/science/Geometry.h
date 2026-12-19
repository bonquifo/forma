// Distance / angle / signed dihedral with explicit handling of degenerate input.
#pragma once
#include "core/Document.h"
#include <QString>
#include <optional>
#include <vector>

namespace forma {

struct MeasureResult {
    bool ok = false;
    double value = 0;   // Å or degrees
    QString error;      // why the value is undefined (coincident points, collinear atoms, missing atom...)
};

MeasureResult measureDistance(const Vec3& a, const Vec3& b);
MeasureResult measureAngle(const Vec3& a, const Vec3& b, const Vec3& c);        // angle at b, degrees [0,180]
MeasureResult measureDihedral(const Vec3& a, const Vec3& b, const Vec3& c, const Vec3& d); // IUPAC sign, (-180,180]

/// Resolve stable atom references against a document. `minimumImage` applies periodic
/// minimum-image convention between consecutive points when the structure is periodic.
std::optional<std::vector<Vec3>> resolveRefs(const Document& doc, const std::vector<AtomRef>& refs, bool minimumImage,
                                             QString* error = nullptr);
MeasureResult evaluateMeasurement(const Document& doc, const MeasurementData& m);
/// Same as above but against an explicit structure override (used during edit previews).
MeasureResult evaluateMeasurementWith(const Document& doc, const MeasurementData& m, ObjectId overrideId,
                                      const Structure* overrideStructure);
QString formatMeasurement(MeasureType t, const MeasureResult& r, int decimals = -1);

} // namespace forma

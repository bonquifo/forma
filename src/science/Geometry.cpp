#include "Geometry.h"
#include "core/Elements.h"

namespace forma {

MeasureResult measureDistance(const Vec3& a, const Vec3& b) { return {true, length(b - a), {}}; }

MeasureResult measureAngle(const Vec3& a, const Vec3& b, const Vec3& c) {
    Vec3 u = a - b, v = c - b;
    double lu = length(u), lv = length(v);
    if (lu < 1e-6 || lv < 1e-6) return {false, 0, QStringLiteral("Undefined angle: coincident points")};
    double cs = clampd(dot(u, v) / (lu * lv), -1, 1);
    return {true, std::acos(cs) / kDeg, {}};
}

MeasureResult measureDihedral(const Vec3& p0, const Vec3& p1, const Vec3& p2, const Vec3& p3) {
    Vec3 b0 = p0 - p1, b1 = p2 - p1, b2 = p3 - p2;
    double l1 = length(b1);
    if (l1 < 1e-6) return {false, 0, QStringLiteral("Undefined dihedral: central atoms coincide")};
    Vec3 n1 = cross(b0, b1), n2 = cross(b1, b2);
    double ln1 = length(n1), ln2 = length(n2);
    if (ln1 < 1e-6 * length(b0) * l1 || ln2 < 1e-6 * length(b2) * l1 || ln1 < 1e-9 || ln2 < 1e-9)
        return {false, 0, QStringLiteral("Undefined dihedral: three atoms are collinear")};
    // Praxeolitic formula: atan2 gives the IUPAC sign convention (clockwise positive viewed along b1).
    Vec3 b1n = b1 / l1;
    Vec3 v = b0 - b1n * dot(b0, b1n);
    Vec3 w = b2 - b1n * dot(b2, b1n);
    double x = dot(v, w);
    double y = dot(cross(b1n, v), w);
    double ang = std::atan2(y, x) / kDeg;
    if (ang <= -180.0) ang += 360.0;
    return {true, ang, {}};
}

static std::optional<std::vector<Vec3>> resolveImpl(const Document& doc, const std::vector<AtomRef>& refs, bool minimumImage,
                                                    QString* error, ObjectId overrideId, const Structure* overrideS) {
    std::vector<Vec3> pts;
    pts.reserve(refs.size());
    const Structure* first = nullptr;
    for (const AtomRef& r : refs) {
        const Structure* s = (r.structure == overrideId && overrideS) ? overrideS : doc.structure(r.structure);
        if (!s) { if (error) *error = QStringLiteral("Referenced structure no longer exists"); return std::nullopt; }
        const Atom* a = s->atom(r.atom);
        if (!a) { if (error) *error = QStringLiteral("Referenced atom A%1 was deleted").arg(r.atom, 3, 10, QLatin1Char('0')); return std::nullopt; }
        Vec3 p = a->pos;
        if (auto L = s->periodicLattice(); L && (r.image[0] || r.image[1] || r.image[2]))
            p += L->toCartesian({double(r.image[0]), double(r.image[1]), double(r.image[2])});
        if (minimumImage && !pts.empty() && s == first) {
            if (auto L = s->periodicLattice()) p = pts.back() + L->minimumImage(p - pts.back());
        }
        if (!first) first = s;
        pts.push_back(p);
    }
    return pts;
}

std::optional<std::vector<Vec3>> resolveRefs(const Document& doc, const std::vector<AtomRef>& refs, bool minimumImage, QString* error) {
    return resolveImpl(doc, refs, minimumImage, error, kNoObject, nullptr);
}

MeasureResult evaluateMeasurementWith(const Document& doc, const MeasurementData& m, ObjectId overrideId, const Structure* overrideS) {
    QString err;
    auto pts = resolveImpl(doc, m.refs, m.minimumImage, &err, overrideId, overrideS);
    if (!pts) return {false, 0, err};
    size_t need = m.type == MeasureType::Distance ? 2 : (m.type == MeasureType::Angle ? 3 : 4);
    if (pts->size() != need) return {false, 0, QStringLiteral("Measurement needs %1 atoms").arg(need)};
    const auto& p = *pts;
    switch (m.type) {
    case MeasureType::Distance: return measureDistance(p[0], p[1]);
    case MeasureType::Angle: return measureAngle(p[0], p[1], p[2]);
    case MeasureType::Dihedral: return measureDihedral(p[0], p[1], p[2], p[3]);
    }
    return {};
}

MeasureResult evaluateMeasurement(const Document& doc, const MeasurementData& m) {
    return evaluateMeasurementWith(doc, m, kNoObject, nullptr);
}

QString formatMeasurement(MeasureType t, const MeasureResult& r, int decimals) {
    if (!r.ok) return QStringLiteral("\u2014");
    if (t == MeasureType::Distance) return QStringLiteral("%1 \u00C5").arg(r.value, 0, 'f', decimals < 0 ? 4 : decimals);
    return QStringLiteral("%1\u00B0").arg(r.value, 0, 'f', decimals < 0 ? 1 : decimals);
}

} // namespace forma

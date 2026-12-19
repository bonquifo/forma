#include "SceneObjects.h"

namespace forma {

QString objectKindKey(ObjectKind k) {
    switch (k) {
    case ObjectKind::Group: return QStringLiteral("group");
    case ObjectKind::Structure: return QStringLiteral("structure");
    case ObjectKind::UnitCell: return QStringLiteral("unit-cell");
    case ObjectKind::Plane: return QStringLiteral("plane");
    case ObjectKind::Measurement: return QStringLiteral("measurement");
    case ObjectKind::Annotation: return QStringLiteral("annotation");
    case ObjectKind::Orbital: return QStringLiteral("orbital");
    case ObjectKind::NodalSurfaces: return QStringLiteral("nodal-surfaces");
    case ObjectKind::Axes: return QStringLiteral("axes");
    case ObjectKind::Volume: return QStringLiteral("volume");
    case ObjectKind::Nucleus: return QStringLiteral("nucleus");
    }
    return QStringLiteral("group");
}

ObjectKind objectKindFromKey(const QString& k) {
    static const std::pair<const char*, ObjectKind> map[] = {
        {"group", ObjectKind::Group}, {"structure", ObjectKind::Structure}, {"unit-cell", ObjectKind::UnitCell},
        {"plane", ObjectKind::Plane}, {"measurement", ObjectKind::Measurement}, {"annotation", ObjectKind::Annotation},
        {"orbital", ObjectKind::Orbital}, {"nodal-surfaces", ObjectKind::NodalSurfaces}, {"axes", ObjectKind::Axes},
        {"volume", ObjectKind::Volume}, {"nucleus", ObjectKind::Nucleus}};
    for (auto& [s, v] : map)
        if (k == QLatin1String(s)) return v;
    return ObjectKind::Group;
}

QString representationName(Representation r) {
    switch (r) {
    case Representation::BallAndStick: return QStringLiteral("Ball and stick");
    case Representation::SpaceFilling: return QStringLiteral("Space filling");
    case Representation::Wireframe: return QStringLiteral("Wireframe");
    case Representation::Sticks: return QStringLiteral("Sticks");
    case Representation::MolecularSurface: return QStringLiteral("Molecular surface");
    case Representation::Ribbon: return QStringLiteral("Ribbon");
    }
    return {};
}
QString representationKey(Representation r) {
    switch (r) {
    case Representation::BallAndStick: return QStringLiteral("ball-and-stick");
    case Representation::SpaceFilling: return QStringLiteral("space-filling");
    case Representation::Wireframe: return QStringLiteral("wireframe");
    case Representation::Sticks: return QStringLiteral("sticks");
    case Representation::MolecularSurface: return QStringLiteral("surface");
    case Representation::Ribbon: return QStringLiteral("ribbon");
    }
    return {};
}
Representation representationFromKey(const QString& k) {
    if (k == QLatin1String("space-filling")) return Representation::SpaceFilling;
    if (k == QLatin1String("wireframe")) return Representation::Wireframe;
    if (k == QLatin1String("sticks")) return Representation::Sticks;
    if (k == QLatin1String("surface")) return Representation::MolecularSurface;
    if (k == QLatin1String("ribbon")) return Representation::Ribbon;
    return Representation::BallAndStick;
}

QString colorSchemeKey(ColorScheme c) {
    switch (c) {
    case ColorScheme::Studio: return QStringLiteral("studio");
    case ColorScheme::Cpk: return QStringLiteral("cpk");
    case ColorScheme::Uniform: return QStringLiteral("uniform");
    case ColorScheme::PartialCharge: return QStringLiteral("partial-charge");
    }
    return QStringLiteral("studio");
}
ColorScheme colorSchemeFromKey(const QString& k) {
    if (k == QLatin1String("cpk")) return ColorScheme::Cpk;
    if (k == QLatin1String("uniform")) return ColorScheme::Uniform;
    if (k == QLatin1String("partial-charge")) return ColorScheme::PartialCharge;
    return ColorScheme::Studio;
}

QString clipSideKey(ClipSide c) {
    switch (c) {
    case ClipSide::None: return QStringLiteral("none");
    case ClipSide::Positive: return QStringLiteral("positive");
    case ClipSide::Negative: return QStringLiteral("negative");
    }
    return QStringLiteral("none");
}
ClipSide clipSideFromKey(const QString& k) {
    if (k == QLatin1String("positive")) return ClipSide::Positive;
    if (k == QLatin1String("negative")) return ClipSide::Negative;
    return ClipSide::None;
}

QString planeExtentKey(PlaneExtent e) {
    switch (e) {
    case PlaneExtent::UnitCell: return QStringLiteral("unit-cell");
    case PlaneExtent::Supercell: return QStringLiteral("supercell");
    case PlaneExtent::Viewport: return QStringLiteral("viewport");
    }
    return QStringLiteral("supercell");
}
PlaneExtent planeExtentFromKey(const QString& k) {
    if (k == QLatin1String("unit-cell")) return PlaneExtent::UnitCell;
    if (k == QLatin1String("viewport")) return PlaneExtent::Viewport;
    return PlaneExtent::Supercell;
}

QString measureTypeKey(MeasureType t) {
    switch (t) {
    case MeasureType::Distance: return QStringLiteral("distance");
    case MeasureType::Angle: return QStringLiteral("angle");
    case MeasureType::Dihedral: return QStringLiteral("dihedral");
    }
    return QStringLiteral("distance");
}
MeasureType measureTypeFromKey(const QString& k) {
    if (k == QLatin1String("angle")) return MeasureType::Angle;
    if (k == QLatin1String("dihedral")) return MeasureType::Dihedral;
    return MeasureType::Distance;
}

QString orbitalRepKey(OrbitalRep r) {
    switch (r) {
    case OrbitalRep::Volumetric: return QStringLiteral("volumetric");
    case OrbitalRep::Isosurface: return QStringLiteral("isosurface");
    case OrbitalRep::PointCloud: return QStringLiteral("points");
    case OrbitalRep::Slice: return QStringLiteral("slice");
    }
    return QStringLiteral("volumetric");
}
OrbitalRep orbitalRepFromKey(const QString& k) {
    if (k == QLatin1String("isosurface")) return OrbitalRep::Isosurface;
    if (k == QLatin1String("points")) return OrbitalRep::PointCloud;
    if (k == QLatin1String("slice")) return OrbitalRep::Slice;
    return OrbitalRep::Volumetric;
}
QString orbitalRepName(OrbitalRep r) {
    switch (r) {
    case OrbitalRep::Volumetric: return QStringLiteral("Volumetric (density)");
    case OrbitalRep::Isosurface: return QStringLiteral("Isosurface (signed \u03C8)");
    case OrbitalRep::PointCloud: return QStringLiteral("Probability samples");
    case OrbitalRep::Slice: return QStringLiteral("Density slice");
    }
    return {};
}

} // namespace forma

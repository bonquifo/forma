// Canonical units and explicit conversions.
//
// Model coordinates are stored in ångström (Å) as double precision.
// Orbital and volumetric grids carry an explicit LengthUnit tag; hydrogenic
// orbitals are evaluated in bohr (a0).  Conversions happen only through the
// helpers below (CODATA 2022 values).
#pragma once
#include <QString>

namespace forma {

enum class LengthUnit { Angstrom, Nanometre, Picometre, Bohr };

constexpr double kBohrInAngstrom = 0.529177210544;   // CODATA 2022 a0 in Å
constexpr double kAngstromInBohr = 1.0 / kBohrInAngstrom;
constexpr double kHartreeInEv = 27.211386245981;      // CODATA 2022
constexpr double kKcalPerMolInKJ = 4.184;

inline double toAngstrom(double v, LengthUnit u) {
    switch (u) {
    case LengthUnit::Angstrom: return v;
    case LengthUnit::Nanometre: return v * 10.0;
    case LengthUnit::Picometre: return v * 0.01;
    case LengthUnit::Bohr: return v * kBohrInAngstrom;
    }
    return v;
}
inline double fromAngstrom(double a, LengthUnit u) {
    switch (u) {
    case LengthUnit::Angstrom: return a;
    case LengthUnit::Nanometre: return a * 0.1;
    case LengthUnit::Picometre: return a * 100.0;
    case LengthUnit::Bohr: return a * kAngstromInBohr;
    }
    return a;
}
inline QString unitSymbol(LengthUnit u) {
    switch (u) {
    case LengthUnit::Angstrom: return QStringLiteral("\u00C5");
    case LengthUnit::Nanometre: return QStringLiteral("nm");
    case LengthUnit::Picometre: return QStringLiteral("pm");
    case LengthUnit::Bohr: return QStringLiteral("a\u2080");
    }
    return {};
}
inline QString unitKey(LengthUnit u) {
    switch (u) {
    case LengthUnit::Angstrom: return QStringLiteral("angstrom");
    case LengthUnit::Nanometre: return QStringLiteral("nm");
    case LengthUnit::Picometre: return QStringLiteral("pm");
    case LengthUnit::Bohr: return QStringLiteral("bohr");
    }
    return {};
}
inline LengthUnit unitFromKey(const QString& k) {
    if (k == QLatin1String("nm")) return LengthUnit::Nanometre;
    if (k == QLatin1String("pm")) return LengthUnit::Picometre;
    if (k == QLatin1String("bohr")) return LengthUnit::Bohr;
    return LengthUnit::Angstrom;
}

} // namespace forma

// Schematic nucleus model.  Purely illustrative: nucleon positions are a
// deterministic compact packing, not a nuclear-structure calculation.
#pragma once
#include "core/Math.h"
#include <QString>
#include <vector>

namespace forma {

struct IsotopeInfo {
    int z = 1, a = 1;
    bool tabulated = false;   // present in FORMA's small isotope table (stable or well-known)
    QString note;             // "stable", "radioactive (t½ = …)", "most abundant" ...
};
IsotopeInfo isotopeInfo(int z, int a);
/// Known isotopes for the element (mass numbers) from FORMA's table; may be empty for heavy elements.
std::vector<int> knownIsotopes(int z);
QString isotopeLabel(int z, int a);  // "²⁸Si"

struct Nucleon { Vec3 pos; bool proton; };   // pos in femtometres
/// Compact deterministic packing of A nucleons (Z protons) inside R ≈ 1.2·A^(1/3) fm.
std::vector<Nucleon> packNucleus(int z, int a);
double nuclearRadiusFm(int a);

} // namespace forma

// Periodic-table data used across FORMA.
//
// Sources: standard atomic weights (IUPAC CIAAW 2021, abridged), covalent
// radii (Cordero et al., Dalton Trans. 2008), van der Waals radii (Bondi 1964,
// Mantina et al. 2009 for main group gaps; 2.0 Å flagged estimate otherwise),
// Jmol CPK colours, most-abundant (or longest-lived) isotope mass numbers.
#pragma once
#include <QString>
#include <cstdint>

namespace forma {

struct ElementInfo {
    int z;
    const char* symbol;
    const char* name;
    double mass;          // standard atomic weight (u); bracketed values = most stable isotope
    double covalent;      // single-bond covalent radius, Å
    double vdw;           // van der Waals radius, Å
    bool vdwEstimated;    // true where no tabulated value was available
    uint32_t cpk;         // Jmol colour 0xRRGGBB
    int commonA;          // most abundant / longest lived isotope mass number
};

constexpr int kMaxZ = 118;

const ElementInfo& element(int z);            // z outside 1..118 returns a dummy (z=0, "X")
int elementFromSymbol(const QString& symbol);  // case-insensitive; 0 if unknown
QString elementSymbol(int z);
QString elementName(int z);

/// FORMA studio display colour (illustrative, not a physical property).
uint32_t studioColor(int z);

} // namespace forma

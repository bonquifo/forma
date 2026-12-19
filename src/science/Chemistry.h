// Molecular chemistry utilities implemented in FORMA (no external dependency).
#pragma once
#include "core/Structure.h"
#include <QString>
#include <QStringList>
#include <memory>
#include <vector>

namespace forma {

/// Perceive covalent bonds (non-periodic) from covalent radii; marks bonds inferred.
void perceiveBonds(Structure& s, double tolerance = 0.45);

/// Atom indices on the `c` side of bond b–c.  Fails for ring bonds (rotation would break a ring).
struct TorsionSide {
    bool ok = false;
    QString error;
    std::vector<int> moving;  // indices that rotate (includes c)
};
TorsionSide torsionMovingSide(const Structure& s, AtomId b, AtomId c);

struct TorsionEdit {
    bool ok = false;
    QString error;
    std::shared_ptr<Structure> result;
    double before = 0, after = 0;   // dihedral a-b-c-d, degrees
};
/// Rotate the connected side of bond b–c so that dihedral(a,b,c,d) = target (degrees).
/// Rigid rotation about the b→c axis keeps every bond length and angle on the moving side.
TorsionEdit setDihedral(const Structure& s, AtomId a, AtomId b, AtomId c, AtomId d, double targetDeg);

/// Move atom set so that distance(a, b) equals `length` (b side translates along a→b).
TorsionEdit setBondLength(const Structure& s, AtomId a, AtomId b, double length);

bool bondInRing(const Structure& s, AtomId a, AtomId b);
/// Smallest set of smallest rings (approximate, by BFS per bond); returns atom-index cycles.
std::vector<std::vector<int>> findRings(const Structure& s, int maxSize = 12);

struct ChemIssue {
    enum Kind { Valence, Clash, Coincident, Disconnected, Info } kind = Info;
    QString text;
    std::vector<AtomId> atoms;
    bool blocking = false;   // prevents committing an edit unless the user overrides
};
std::vector<ChemIssue> validateValence(const Structure& s);
/// Non-bonded pairs (excluding 1-2 and 1-3) closer than `scale`·(vdW_i + vdW_j).
std::vector<ChemIssue> findClashes(const Structure& s, double scale = 0.55, int maxReports = 50);
std::vector<ChemIssue> validateStructure(const Structure& s);

int bondValenceSum(const Structure& s, int atomIndex);   // sum of bond orders (aromatic counted as 1.5)
QStringList allowedValences(int z, int charge);

/// Add hydrogens to satisfy the lowest allowed valence using VSEPR-like placement.
/// Returns the new structure and the number of hydrogens added (label "inferred").
std::shared_ptr<Structure> addHydrogensGeometric(const Structure& s, const std::vector<AtomId>& onlyAtoms, int* added = nullptr);
std::shared_ptr<Structure> removeHydrogens(const Structure& s, const std::vector<AtomId>& onlyAtoms, int* removed = nullptr);

/// Atom label used across the UI: element + A### id, e.g. "C (A021)".
QString atomDisplayName(const Atom& a);
QString atomIdText(AtomId id);

} // namespace forma

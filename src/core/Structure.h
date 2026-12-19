// Atomistic structure: molecules, periodic crystals (materialised supercells)
// and finite particles.  Coordinates are Cartesian Å, double precision.
// Atom/bond IDs are stable for the life of the structure and survive edits,
// undo/redo and save/load; they are never reused within a structure.
#pragma once
#include "Lattice.h"
#include "Math.h"
#include <QString>
#include <QStringList>
#include <cstdint>
#include <optional>
#include <unordered_map>
#include <vector>

namespace forma {

using AtomId = uint32_t;
using BondId = uint32_t;
constexpr AtomId kNoAtom = 0;

enum class BondOrder : uint8_t { Unknown = 0, Single = 1, Double = 2, Triple = 3, Aromatic = 4 };
double bondOrderValue(BondOrder o);
QString bondOrderName(BondOrder o);

struct Atom {
    AtomId id = kNoAtom;
    int z = 6;
    int isotope = 0;        // mass number; 0 = natural isotopic composition
    int charge = 0;         // formal charge
    Vec3 pos;               // Cartesian Å
    QString label;          // site label (CIF) or user label
    double occupancy = 1.0; // crystallographic occupancy
    bool frozen = false;    // excluded from relaxation / constraint motion
    // Crystal bookkeeping (supercells materialised from a basis)
    int basisIndex = -1;
    int image[3] = {0, 0, 0};
    // Biomolecular metadata (PDB)
    QString atomName, resName, chain;
    int resSeq = 0;
    bool hetero = false;
    // Stereo parity as read from MOL/SDF (0 none, 1 odd, 2 even, 3 either); preserved on write
    int parity = 0;
    int numExplicitH = -1;   // -1 = not specified by source
};

struct Bond {
    BondId id = 0;
    AtomId a = kNoAtom, b = kNoAtom;
    BondOrder order = BondOrder::Single;
    bool inferred = false;   // perceived from geometry rather than read from the source
    int stereo = 0;          // MOL bond stereo (1 wedge, 6 hash, 4 either, 3 cis/trans either)
    int image[3] = {0, 0, 0}; // periodic: atom b lives in this neighbouring supercell image
    bool periodic() const { return image[0] || image[1] || image[2]; }
};

struct BasisSite {
    int z = 14;
    Vec3 frac;               // fractional coordinates in the conventional cell
    QString label;
    double occupancy = 1.0;
    int charge = 0;
};

struct CrystalInfo {
    Lattice cell;                 // conventional cell
    QString spaceGroup;           // Hermann–Mauguin symbol, e.g. "F d -3 m"
    int spaceGroupNumber = 0;
    bool symmetryValid = false;   // false once an edit breaks the recorded symmetry
    QString symmetryNote;
    std::vector<BasisSite> basis; // all sites of the conventional cell (symmetry expanded)
    int rep[3] = {1, 1, 1};       // conventional cells along a, b, c in the supercell
    bool periodic = true;         // periodic bulk (true) or finite particle (false)
    Lattice supercell() const { return cell.supercell(rep[0], rep[1], rep[2]); }
};

enum class StructureKind { Molecule, Crystal, Particle, Biomolecule };

class Structure {
public:
    QString name;
    StructureKind kind = StructureKind::Molecule;
    std::vector<Atom> atoms;
    std::vector<Bond> bonds;
    std::optional<CrystalInfo> crystal;
    bool connectivityInferred = false; // bonds perceived from geometry (XYZ, CIF)
    QString sourceFormat;              // "xyz", "sdf", "pdb", "cif", "smiles", "generated", ...
    QStringList warnings;              // import/perception notes shown to the user
    AtomId nextAtomId = 1;
    BondId nextBondId = 1;

    // ---- construction helpers ------------------------------------------------
    AtomId addAtom(Atom a);  // assigns a fresh id when a.id == 0
    BondId addBond(AtomId a, AtomId b, BondOrder order = BondOrder::Single, bool inferred = false);
    void removeAtoms(const std::vector<AtomId>& ids); // also removes incident bonds
    void removeBond(BondId id);
    /// Rebuild lookup tables; call after mutating atoms/bonds directly.
    void finalize();

    // ---- queries (valid after finalize) --------------------------------------
    int indexOf(AtomId id) const;
    int bondIndexOf(BondId id) const;
    const Atom* atom(AtomId id) const;
    Atom* atomMut(AtomId id);
    const Bond* findBond(AtomId a, AtomId b) const;
    const std::vector<int>& neighbors(int atomIndex) const { return m_adj[atomIndex]; } // indices
    const std::vector<int>& incidentBonds(int atomIndex) const { return m_adjBonds[atomIndex]; }
    Box3 bounds(double pad = 0) const;
    Vec3 centroid() const;
    bool isPeriodic() const { return crystal && crystal->periodic; }
    /// Lattice used for periodic distances (supercell); nullopt when not periodic.
    std::optional<Lattice> periodicLattice() const;
    /// Cartesian position of the far end of a bond, honouring its periodic image.
    Vec3 bondEndB(const Bond& b) const;

    QString formula() const;            // Hill notation, e.g. "C2H6O"
    QString formulaHtml() const;        // with <sub> digits
    double molecularMass() const;       // u (standard atomic weights)
    int countElement(int z) const;

private:
    std::unordered_map<AtomId, int> m_index;
    std::unordered_map<BondId, int> m_bondIndex;
    std::vector<std::vector<int>> m_adj;
    std::vector<std::vector<int>> m_adjBonds;
};

} // namespace forma

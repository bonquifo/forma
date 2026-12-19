// Crystal and particle tools.
#pragma once
#include "core/Structure.h"
#include <QString>
#include <memory>
#include <vector>

namespace forma {

/// Conventional diamond-cubic cell (Fd-3m, origin choice 1): 8 sites.
CrystalInfo diamondCrystal(int z = 14, double a = 5.431);
/// Conventional rock-salt cell (Fm-3m): 4 cations at 4a + 4 anions at 4b.
CrystalInfo rockSaltCrystal(int zCation = 11, int zAnion = 17, double a = 5.6402);

/// Estimated bytes for a materialised supercell (atoms + bonds + render instances).
size_t estimateSupercellBytes(const CrystalInfo& c, int na, int nb, int nc);

/// Materialise a periodic supercell: each physical site exactly once; bonds perceived
/// with the minimum-image convention (periodic bonds carry an image offset).
std::shared_ptr<Structure> buildSupercell(const CrystalInfo& c, const QString& name, double bondTolerance = 0.45);

/// Perceive bonds from covalent radii (+tolerance) across periodic boundaries.
void perceivePeriodicBonds(Structure& s, double tolerance = 0.45);

/// Display-only copies of sites lying on the low faces of the supercell, drawn on the
/// opposite faces so a bulk cell looks closed.  They never change physical site counts.
struct DisplayImage { int atomIndex; Vec3 pos; int shift[3]; };
std::vector<DisplayImage> boundaryImages(const Structure& s, double tolFrac = 1e-4);

enum class EditScope { ThisSiteOnly, EquivalentSites };

/// Change cell parameters keeping fractional coordinates fixed. Fails (nullptr, *error) on invalid input.
std::shared_ptr<Structure> withCellParams(const Structure& s, const CellParams& p, QString* error = nullptr);
/// Rebuild the supercell from the basis with a new replication (drops site-specific edits).
std::shared_ptr<Structure> replicate(const Structure& s, int na, int nb, int nc, QString* error = nullptr);
/// Remove sites. EquivalentSites removes every image of the same basis site (periodic edit).
std::shared_ptr<Structure> makeVacancies(const Structure& s, const std::vector<AtomId>& ids, EditScope scope);
/// Change species of sites.
std::shared_ptr<Structure> substituteSites(const Structure& s, const std::vector<AtomId>& ids, int newZ, EditScope scope);
/// Crop a finite particle (non-periodic) by sphere or box (Å, Cartesian).
std::shared_ptr<Structure> cropSphere(const Structure& s, const Vec3& center, double radius);
std::shared_ptr<Structure> cropBox(const Structure& s, const Vec3& lo, const Vec3& hi);

struct SurfaceReport {
    int bulkCoordination = 0;
    int surfaceAtoms = 0;
    std::vector<AtomId> surface;           // under-coordinated sites
    std::vector<std::pair<int, int>> histogram; // coordination -> count
};
SurfaceReport analyzeSurface(const Structure& s);

struct SymmetryCheck {
    bool checked = false;
    bool valid = false;
    int operations = 0;
    QString message;
};
/// Re-verify the recorded space group against the current sites (Gemmi operations).
SymmetryCheck verifySymmetry(const Structure& s, int maxAtoms = 60000);

/// Intersection polygon of the plane {x : n·x = d} with the parallelepiped origin + [0,1]³·(A,B,C).
std::vector<Vec3> planeCellPolygon(const Vec3& origin, const Vec3& A, const Vec3& B, const Vec3& C, const Vec3& n, double d);
double polygonArea(const std::vector<Vec3>& poly);

/// Human-readable space-group label, e.g. "Fd-3m (227)".
QString spaceGroupLabel(const CrystalInfo& c);

} // namespace forma

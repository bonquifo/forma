// Chemistry services backed by RDKit (BSD-3-Clause). Built only when
// FORMA_HAVE_RDKIT is defined; otherwise every call reports that the service
// is unavailable and leaves the input untouched.
#pragma once
#include "core/Structure.h"
#include <QString>
#include <QStringList>
#include <atomic>
#include <functional>
#include <memory>
#include <vector>

namespace forma {

bool rdkitAvailable();
QString rdkitVersionString();

struct SmilesBuild {
    std::shared_ptr<Structure> structure;
    QString error;
    QStringList warnings;
    QString canonicalSmiles;
};
/// SMILES → explicit-H 3D structure (ETKDGv3 embedding with fixed seed, then MMFF94 if parameters exist).
SmilesBuild buildFromSmiles(const QString& smiles, uint64_t seed = 42, bool optimize = true);

struct SanitizeReport {
    bool available = false;
    bool ok = false;
    QStringList problems;           // valence / kekulisation failures (RDKit messages)
    QString canonicalSmiles;
    std::vector<std::pair<AtomId, QString>> cip;   // R/S labels from 3D coordinates
    int stereocenters = 0;
};
SanitizeReport sanitizeCheck(const Structure& s);

struct RelaxOptions {
    QString method = QStringLiteral("MMFF94");   // "MMFF94", "MMFF94s" or "UFF"
    int maxIterations = 2000;
    double forceTol = 1e-4;     // kcal/mol/Å
    double energyTol = 1e-6;
    std::vector<AtomId> frozen;
};
struct RelaxResult {
    bool ok = false;
    bool converged = false;
    bool cancelled = false;
    QString error;
    QString method;
    QString energyUnit = QStringLiteral("kcal/mol");
    double energyBefore = 0, energyAfter = 0;
    int iterations = 0;
    double rmsd = 0;            // Å, all atoms, before vs after (no alignment: frozen frame)
    std::shared_ptr<Structure> result;
};
RelaxResult relaxStructure(const Structure& s, const RelaxOptions& opt, const std::atomic<bool>* cancel = nullptr,
                           const std::function<void(double)>& progress = {});

/// Add explicit hydrogens with RDKit coordinates (requires valid bond orders).
std::shared_ptr<Structure> addHydrogensRDKit(const Structure& s, int* added, QString* error);

} // namespace forma

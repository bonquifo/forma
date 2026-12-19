// Geometric constraints built from pinned measurements.
#pragma once
#include "core/Document.h"
#include <QString>
#include <memory>
#include <vector>

namespace forma {

struct ConstraintResidual {
    ObjectId measurement = kNoObject;
    QString name;
    MeasureType type = MeasureType::Distance;
    double target = 0, value = 0, residual = 0;
    bool defined = true;
    bool satisfied = true;
};

/// Residuals of all active constraints touching `structureId`, evaluated against
/// `overrideStructure` when given (e.g. an edit preview).
std::vector<ConstraintResidual> evaluateConstraints(const Document& doc, ObjectId structureId, const Structure* overrideStructure = nullptr);
bool allSatisfied(const std::vector<ConstraintResidual>& r);

struct ConstraintSolve {
    bool ok = false;
    std::shared_ptr<Structure> result;     // null when the solve failed (the last valid model is kept)
    std::vector<ConstraintResidual> residuals;
    int iterations = 0;
    QString message;
};
/// Iterative projection (SHAKE-like) that moves non-pinned, non-frozen atoms to satisfy
/// distance, angle and dihedral constraints. Conflicting constraints leave residuals.
ConstraintSolve solveConstraints(const Document& doc, ObjectId structureId, const Structure& start,
                                 const std::vector<AtomId>& pinned, int maxIterations = 500);

} // namespace forma

// File adapters. All parsers are bounded (size/count limits) and never execute
// content.  Each import keeps the original bytes so the project can preserve the
// input; each export reports information that the target format cannot hold.
#pragma once
#include "core/Structure.h"
#include <QByteArray>
#include <QString>
#include <QStringList>
#include <memory>

namespace forma {

struct ImportResult {
    std::shared_ptr<Structure> structure;
    QStringList warnings;
    QString error;        // non-empty → import failed, nothing was created
    QString format;       // detected format key
    bool ok() const { return structure && error.isEmpty(); }
};

struct ExportResult {
    QByteArray data;
    QStringList warnings; // information lost in this format
    QString error;
    bool ok() const { return error.isEmpty(); }
};

constexpr qint64 kMaxImportBytes = qint64(512) << 20;  // 512 MB
constexpr int kMaxImportAtoms = 2'000'000;

QString detectFormat(const QString& fileName, const QByteArray& head);
ImportResult importStructure(const QString& fileName, const QByteArray& data, const QString& formatHint = {});

ImportResult readXyz(const QByteArray& data);
ExportResult writeXyz(const Structure& s);
ImportResult readMol(const QByteArray& data);          // MOL / first record of SDF (V2000 or V3000)
ExportResult writeMol(const Structure& s, bool sdf);   // V2000 (V3000 above 999 atoms)
ImportResult readPdb(const QByteArray& data);
ExportResult writePdb(const Structure& s);
ImportResult readCif(const QByteArray& data);          // small-molecule / inorganic CIF via Gemmi
ExportResult writeCif(const Structure& s);
QString gemmiVersionString();

QStringList supportedImportFilters();
QStringList supportedExportFilters();

} // namespace forma

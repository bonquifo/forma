// Built-in launch scenes and sample documents (all offline, redistributable).
#pragma once
#include "core/Document.h"
#include <QString>
#include <QStringList>
#include <memory>

namespace forma {

struct SampleInfo {
    QString key;          // "silicon", "conformer", "orbital", ...
    QString title;
    QString subtitle;
    QString category;     // "Launch scenes", "Crystals", "Molecules", "Atoms"
    QString attribution;
};
QList<SampleInfo> sampleCatalog();

/// Creates a sample document; returns nullptr and sets *error on failure.
std::unique_ptr<Document> makeSample(const QString& key, QString* error = nullptr);

std::unique_ptr<Document> makeSiliconStudy(int rep = 4);
std::unique_ptr<Document> makeConformerStudy(QString* error = nullptr);
std::unique_ptr<Document> makeOrbitalStudy(int n = 3, int l = 2, int m = -2);
std::unique_ptr<Document> makeMoleculeDocument(const QString& resource, const QString& title, QString* error = nullptr);
std::unique_ptr<Document> makeSaltStudy(int rep = 5);
std::unique_ptr<Document> makeNucleusStudy(int z = 14, int a = 28);
std::unique_ptr<Document> documentForStructure(std::shared_ptr<Structure> s, const QString& title);

/// Topology-based choice of the conformer torsion (phenyl ortho–ipso–pyridyl C2–N1).
bool findBiarylTorsion(const Structure& s, AtomId out[4]);

QByteArray readSampleResource(const QString& name);

} // namespace forma

// .forma project files (ZIP container, schema documented in docs/PROJECT_SCHEMA.md).
#pragma once
#include "core/Document.h"
#include <QByteArray>
#include <QString>
#include <QStringList>
#include <functional>
#include <memory>

namespace forma {

constexpr int kProjectSchemaVersion = 1;
constexpr const char* kProjectFormatId = "forma-project";

struct ProjectLimits {
    int maxEntries = 4096;
    qint64 maxEntryBytes = qint64(1) << 30;     // 1 GiB per entry
    qint64 maxTotalBytes = qint64(4) << 30;     // 4 GiB uncompressed
    double maxCompressionRatio = 1000.0;        // zip-bomb guard
};

struct ProjectLoadResult {
    std::unique_ptr<Document> doc;
    QStringList warnings;
    QString error;
    int migratedFrom = 0;   // schema version of the file if it was migrated
};

QJsonObject documentToJson(const Document& doc);
/// Builds a document from JSON (applying migrations). `blobs` supplies binary entries by path.
ProjectLoadResult documentFromJson(QJsonObject root, const std::function<QByteArray(const QString&)>& blob);
/// Apply schema migrations in place; returns the original version or -1 when unsupported.
int migrateProjectJson(QJsonObject& root, QStringList* notes = nullptr);

QByteArray saveProjectBytes(const Document& doc, QString* error = nullptr);
/// Atomic save (temporary file + rename). Never leaves a truncated project behind.
bool saveProjectFile(const Document& doc, const QString& path, QString* error = nullptr);
ProjectLoadResult loadProjectBytes(const QByteArray& zip, const ProjectLimits& limits = {});
ProjectLoadResult loadProjectFile(const QString& path, const ProjectLimits& limits = {});

/// Entry names must be relative, use '/', contain no '..' or drive/UNC prefixes.
bool isSafeArchivePath(const QString& path);

} // namespace forma

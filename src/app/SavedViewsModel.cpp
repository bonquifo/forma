#include "SavedViewsModel.h"
#include "AppController.h"
#include <QMutexLocker>

namespace forma {

// ------------------------------------------------------------------ provider
static ThumbnailProvider* g_provider = nullptr;

ThumbnailProvider* ThumbnailProvider::instance() {
    if (!g_provider) g_provider = new ThumbnailProvider();   // ownership passes to the QML engine
    return g_provider;
}

void ThumbnailProvider::put(const QString& key, const QImage& img) {
    QMutexLocker lock(&m_mutex);
    m_images.insert(key, img);
}

QImage ThumbnailProvider::get(const QString& key) const {
    QMutexLocker lock(&m_mutex);
    return m_images.value(key);
}

QImage ThumbnailProvider::requestImage(const QString& id, QSize* size, const QSize& requested) {
    // id = "<key>?<stamp>" (the stamp only defeats QML's image cache)
    const QString key = id.section(QLatin1Char('?'), 0, 0);
    QImage img = get(key);
    if (img.isNull()) {
        img = QImage(requested.isValid() ? requested : QSize(8, 8), QImage::Format_ARGB32_Premultiplied);
        img.fill(Qt::transparent);
    }
    if (size) *size = img.size();
    return img;
}

// ------------------------------------------------------------------ model
SavedViewsModel::SavedViewsModel(AppController* app) : m_app(app) {}

int SavedViewsModel::rowCount(const QModelIndex& parent) const { return parent.isValid() ? 0 : m_count; }

QHash<int, QByteArray> SavedViewsModel::roleNames() const {
    return {{NameRole, "name"}, {SubtitleRole, "subtitle"}, {ThumbRole, "thumb"}, {ActiveRole, "active"}, {ViewIdRole, "viewId"},
            {ProjectionRole, "projection"}};
}

QString SavedViewsModel::thumbKey(uint64_t viewId) const { return m_app->document().uuid + QLatin1Char('-') + QString::number(viewId); }

QVariant SavedViewsModel::data(const QModelIndex& index, int role) const {
    const auto& views = m_app->document().savedViews;
    if (index.row() < 0 || index.row() >= int(views.size())) return {};
    const SavedView& v = views[index.row()];
    switch (role) {
    case NameRole: return v.name;
    case SubtitleRole: return v.subtitle;
    case ThumbRole: {
        int stamp = m_thumbStamp.value(v.id, 0);
        if (!stamp) return QString();
        return QStringLiteral("image://thumbs/%1?%2").arg(thumbKey(v.id)).arg(stamp);
    }
    case ActiveRole: return index.row() == m_active;
    case ViewIdRole: return QVariant::fromValue<quint64>(v.id);
    case ProjectionRole: return v.camera.orthographic ? QStringLiteral("Orthographic") : QStringLiteral("Perspective");
    }
    return {};
}

void SavedViewsModel::rebuild() {
    beginResetModel();
    m_count = int(m_app->document().savedViews.size());
    if (m_active >= m_count) m_active = -1;
    endResetModel();
    emit countChanged();
}

void SavedViewsModel::setActive(int i) {
    if (i == m_active) return;
    int old = m_active;
    m_active = i;
    if (old >= 0 && old < m_count) emit dataChanged(index(old), index(old), {ActiveRole});
    if (i >= 0 && i < m_count) emit dataChanged(index(i), index(i), {ActiveRole});
    emit activeChanged();
}

void SavedViewsModel::thumbnailUpdated(uint64_t viewId) {
    m_thumbStamp[viewId] = m_thumbStamp.value(viewId, 0) + 1;
    const auto& views = m_app->document().savedViews;
    for (int i = 0; i < int(views.size()); ++i)
        if (views[i].id == viewId) emit dataChanged(index(i), index(i), {ThumbRole});
}

} // namespace forma

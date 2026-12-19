// Saved views list with live thumbnails (rendered offscreen by the viewport
// renderer and served to QML through an image provider).
#pragma once
#include <QAbstractListModel>
#include <QHash>
#include <QImage>
#include <QMutex>
#include <QQuickImageProvider>

namespace forma {

class AppController;

class ThumbnailProvider : public QQuickImageProvider {
public:
    ThumbnailProvider() : QQuickImageProvider(QQuickImageProvider::Image) {}
    QImage requestImage(const QString& id, QSize* size, const QSize& requested) override;
    static ThumbnailProvider* instance();
    void put(const QString& key, const QImage& img);
    QImage get(const QString& key) const;

private:
    mutable QMutex m_mutex;
    QHash<QString, QImage> m_images;
};

class SavedViewsModel : public QAbstractListModel {
    Q_OBJECT
    Q_PROPERTY(int count READ count NOTIFY countChanged)
    Q_PROPERTY(int activeIndex READ activeIndex NOTIFY activeChanged)
public:
    enum Role { NameRole = Qt::UserRole + 1, SubtitleRole, ThumbRole, ActiveRole, ViewIdRole, ProjectionRole };
    explicit SavedViewsModel(AppController* app);
    int rowCount(const QModelIndex& parent = {}) const override;
    QVariant data(const QModelIndex& index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;
    void rebuild();
    int count() const { return m_count; }
    int activeIndex() const { return m_active; }
    void setActive(int i);
    void thumbnailUpdated(uint64_t viewId);
    QString thumbKey(uint64_t viewId) const;

signals:
    void countChanged();
    void activeChanged();

private:
    AppController* m_app;
    int m_count = 0;
    int m_active = -1;
    QHash<quint64, int> m_thumbStamp;
};

} // namespace forma

#include "GeometryCache.h"
#include "science/Surface.h"
#include <QHash>
#include <QMutex>
#include <list>
#include <map>

namespace forma::geomcache {

namespace {
QMutex g_mutex;
template <class T>
struct Lru {
    size_t limit;
    std::list<std::pair<QString, std::shared_ptr<const T>>> items;
    std::shared_ptr<const T> get(const QString& k) {
        for (auto it = items.begin(); it != items.end(); ++it)
            if (it->first == k) { items.splice(items.begin(), items, it); return items.front().second; }
        return nullptr;
    }
    void put(const QString& k, std::shared_ptr<const T> v) {
        items.emplace_front(k, std::move(v));
        while (items.size() > limit) items.pop_back();
    }
};
Lru<OrbitalVolume> g_volumes{4, {}};
Lru<Mesh> g_meshes{24, {}};
Lru<ProbabilitySamples> g_samples{4, {}};
// structure-derived entries keyed by structure identity; weak to avoid keeping big models alive
std::map<const Structure*, std::pair<std::weak_ptr<const Structure>, std::shared_ptr<const Mesh>>> g_surfaces, g_ribbons;
std::map<const Structure*, QString> g_notes;
} // namespace

double orbitalHalfWidth(int n, int l, double z, double extent) {
    if (extent > 0) return extent;
    return enclosingRadius(n, l, z, 0.999) * 1.04;
}

std::shared_ptr<const OrbitalVolume> orbitalVolume(int n, int l, int m, double z, int samples, double half) {
    const QString key = QStringLiteral("%1/%2/%3/%4/%5/%6").arg(n).arg(l).arg(m).arg(z).arg(samples).arg(half);
    {
        QMutexLocker lock(&g_mutex);
        if (auto v = g_volumes.get(key)) return v;
    }
    auto v = std::make_shared<OrbitalVolume>();
    v->grid = evaluateGrid({n, l, m}, z, samples, half);
    v->halfAngstrom = half * kBohrInAngstrom;
    v->normalized.resize(v->grid.psi.size());
    float inv = v->grid.maxAbs > 0 ? 1.0f / v->grid.maxAbs : 0.0f;
    for (size_t i = 0; i < v->grid.psi.size(); ++i) v->normalized[i] = v->grid.psi[i] * inv;
    QMutexLocker lock(&g_mutex);
    g_volumes.put(key, v);
    return v;
}

std::shared_ptr<const Mesh> orbitalIsosurface(int n, int l, int m, double z, int samples, double half, double iso, int sign) {
    const QString key = QStringLiteral("iso/%1/%2/%3/%4/%5/%6/%7/%8").arg(n).arg(l).arg(m).arg(z).arg(samples).arg(half).arg(iso).arg(sign);
    {
        QMutexLocker lock(&g_mutex);
        if (auto v = g_meshes.get(key)) return v;
    }
    auto vol = orbitalVolume(n, l, m, z, samples, half);
    VolumeGrid vg;
    vg.n[0] = vg.n[1] = vg.n[2] = vol->grid.n;
    const double step = vol->grid.step * kBohrInAngstrom;
    // OrbitalGrid is x fastest; VolumeGrid expects k fastest -> axes (i = z, j = y, k = x)
    vg.origin = Vec3{-half, -half, -half} * kBohrInAngstrom;
    vg.axis[0] = {0, 0, step};
    vg.axis[1] = {0, step, 0};
    vg.axis[2] = {step, 0, 0};
    vg.values = vol->grid.psi;
    auto mesh = std::make_shared<Mesh>(extractIsosurface(vg, float(sign * iso)));
    QMutexLocker lock(&g_mutex);
    g_meshes.put(key, mesh);
    return mesh;
}

std::shared_ptr<const ProbabilitySamples> orbitalSamples(int n, int l, int m, double z, int count, uint64_t seed) {
    const QString key = QStringLiteral("%1/%2/%3/%4/%5/%6").arg(n).arg(l).arg(m).arg(z).arg(count).arg(seed);
    {
        QMutexLocker lock(&g_mutex);
        if (auto v = g_samples.get(key)) return v;
    }
    auto s = std::make_shared<ProbabilitySamples>(sampleDensity({n, l, m}, z, count, seed));
    QMutexLocker lock(&g_mutex);
    g_samples.put(key, s);
    return s;
}

std::shared_ptr<const Mesh> molecularSurface(const std::shared_ptr<const Structure>& s, QString* note) {
    {
        QMutexLocker lock(&g_mutex);
        auto it = g_surfaces.find(s.get());
        if (it != g_surfaces.end() && it->second.first.lock() == s) { if (note) *note = g_notes[s.get()]; return it->second.second; }
    }
    QString n;
    auto mesh = std::make_shared<Mesh>(gaussianSurface(*s, 0.45, 2.0, &n));
    QMutexLocker lock(&g_mutex);
    for (auto it = g_surfaces.begin(); it != g_surfaces.end();) it = it->second.first.expired() ? g_surfaces.erase(it) : std::next(it);
    g_surfaces[s.get()] = {s, mesh};
    g_notes[s.get()] = n;
    if (note) *note = n;
    return mesh;
}

std::shared_ptr<const Mesh> ribbon(const std::shared_ptr<const Structure>& s, QString* why) {
    {
        QMutexLocker lock(&g_mutex);
        auto it = g_ribbons.find(s.get());
        if (it != g_ribbons.end() && it->second.first.lock() == s) return it->second.second;
    }
    auto mesh = std::make_shared<Mesh>(proteinRibbon(*s, why));
    QMutexLocker lock(&g_mutex);
    for (auto it = g_ribbons.begin(); it != g_ribbons.end();) it = it->second.first.expired() ? g_ribbons.erase(it) : std::next(it);
    g_ribbons[s.get()] = {s, mesh};
    return mesh;
}

std::shared_ptr<const Mesh> sphereMesh() {
    static std::shared_ptr<const Mesh> m = std::make_shared<Mesh>(icosphere(3));
    return m;
}

std::shared_ptr<const Mesh> coneMesh(double halfAngle, double length) {
    const QString key = QStringLiteral("cone/%1/%2").arg(halfAngle).arg(length);
    {
        QMutexLocker lock(&g_mutex);
        if (auto v = g_meshes.get(key)) return v;
    }
    auto m = std::make_shared<Mesh>();
    const int seg = 96;
    double r = length * std::tan(halfAngle);
    for (int side : {1, -1}) {
        uint32_t base = uint32_t(m->positions.size() / 3);
        m->positions.insert(m->positions.end(), {0.f, 0.f, 0.f});
        m->normals.insert(m->normals.end(), {0.f, 0.f, float(side)});
        for (int i = 0; i <= seg; ++i) {
            double t = 2 * kPi * i / seg;
            Vec3 p{r * std::cos(t), r * std::sin(t), side * length};
            Vec3 nrm = normalize(Vec3{std::cos(t), std::sin(t), -side * std::tan(halfAngle)});
            m->positions.insert(m->positions.end(), {float(p.x), float(p.y), float(p.z)});
            m->normals.insert(m->normals.end(), {float(nrm.x), float(nrm.y), float(nrm.z)});
        }
        for (int i = 0; i < seg; ++i) m->indices.insert(m->indices.end(), {base, base + 1 + i, base + 2 + i});
    }
    QMutexLocker lock(&g_mutex);
    g_meshes.put(key, m);
    return m;
}

void clear() {
    QMutexLocker lock(&g_mutex);
    g_volumes.items.clear();
    g_meshes.items.clear();
    g_samples.items.clear();
    g_surfaces.clear();
    g_ribbons.clear();
}

} // namespace forma::geomcache

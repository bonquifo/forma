// Offline compute benchmark (not a CTest test): times orbital volume-grid generation and raw
// path-tracer throughput on the sample scenes. Results are printed as JSON.
//   bench_pathtracer [--size WxH] [--spp N] [--scenes a,b,c] [--grids 128,192,256] [--device cpu|cuda] [--bounces N]
//                    [--denoise] [--image-dir DIR]
#include "render/GeometryCache.h"
#include "render/PathTracer.h"
#include "render/SceneSnapshot.h"
#include "science/Samples.h"
#include <QCommandLineParser>
#include <QElapsedTimer>
#include <QFile>
#include <QGuiApplication>
#include <QDir>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <cstdio>

using namespace forma;

int main(int argc, char** argv) {
    QGuiApplication app(argc, argv);
    QCommandLineParser cli;
    QCommandLineOption optSize(QStringLiteral("size"), QStringLiteral("Image size."), QStringLiteral("WxH"), QStringLiteral("1586x992"));
    QCommandLineOption optSpp(QStringLiteral("spp"), QStringLiteral("Samples per pixel."), QStringLiteral("N"), QStringLiteral("16"));
    QCommandLineOption optScenes(QStringLiteral("scenes"), QStringLiteral("Sample scenes."), QStringLiteral("list"),
                                 QStringLiteral("silicon,conformer,orbital,salt,crambin"));
    QCommandLineOption optGrids(QStringLiteral("grids"), QStringLiteral("Orbital grid resolutions."), QStringLiteral("list"),
                                QStringLiteral("128,192,256,384"));
    QCommandLineOption optOut(QStringLiteral("out"), QStringLiteral("Write JSON here as well."), QStringLiteral("file"));
    QCommandLineOption optDevice(QStringLiteral("device"), QStringLiteral("cpu or cuda."), QStringLiteral("name"), QStringLiteral("cpu"));
    QCommandLineOption optBounces(QStringLiteral("bounces"), QStringLiteral("Maximum bounces."), QStringLiteral("N"), QStringLiteral("3"));
    QCommandLineOption optDenoise(QStringLiteral("denoise"), QStringLiteral("Include the denoised resolve in the timing."));
    QCommandLineOption optImages(QStringLiteral("image-dir"), QStringLiteral("Save each final image here."), QStringLiteral("dir"));
    cli.addOptions({optSize, optSpp, optScenes, optGrids, optOut, optDevice, optBounces, optDenoise, optImages});
    cli.addHelpOption();
    cli.process(app);
    const QStringList wh = cli.value(optSize).split(QLatin1Char('x'));
    const QSize size(wh.value(0).toInt(), wh.value(1).toInt());
    const int spp = std::max(1, cli.value(optSpp).toInt());

    QJsonObject root;
    root[QStringLiteral("size")] = cli.value(optSize);
    root[QStringLiteral("spp")] = spp;
    const bool gpu = cli.value(optDevice) == QLatin1String("cuda");
    const int bounces = std::max(1, cli.value(optBounces).toInt());
    root[QStringLiteral("bounces")] = bounces;

    QJsonArray grids;
    for (const QString& g : cli.value(optGrids).split(QLatin1Char(','), Qt::SkipEmptyParts)) {
        const int n = g.toInt();
        geomcache::clear();
        QElapsedTimer t;
        t.start();
        auto vol = geomcache::orbitalVolume(3, 2, -2, 1.0, n, geomcache::orbitalHalfWidth(3, 2, 1.0, 1.0));
        const double ms = t.nsecsElapsed() / 1e6;
        QJsonObject o;
        o[QStringLiteral("resolution")] = n;
        o[QStringLiteral("ms")] = ms;
        o[QStringLiteral("mSamplesPerSec")] = double(n) * n * n / (ms * 1e3);
        grids.append(o);
        fprintf(stderr, "orbital grid %d^3: %.1f ms\n", n, ms);
    }
    root[QStringLiteral("orbitalGrids")] = grids;

    QJsonArray scenes;
    for (const QString& key : cli.value(optScenes).split(QLatin1Char(','), Qt::SkipEmptyParts)) {
        QString err;
        auto doc = makeSample(key, &err);
        if (!doc) { fprintf(stderr, "%s: %s\n", qPrintable(key), qPrintable(err)); continue; }
        SnapshotInput in;
        in.doc = doc.get();
        in.quality = 2;
        auto snap = buildSnapshot(in);
        PathTraceSettings s;
        s.samples = spp;
        s.adaptive = false;
        s.denoise = cli.isSet(optDenoise);
        s.useGpu = gpu;
        s.maxBounces = bounces;
        QElapsedTimer setup;
        setup.start();
        PathTracer pt(snap, doc->homeCamera, size, s);
        const double setupMs = setup.nsecsElapsed() / 1e6;
        QElapsedTimer t;
        t.start();
        while (pt.pass()) {}
        const double ms = t.nsecsElapsed() / 1e6;
        QElapsedTimer tr;
        tr.start();
        const QImage img = pt.image(true);
        const double resolveMs = tr.nsecsElapsed() / 1e6;
        if (cli.isSet(optImages)) {
            QDir().mkpath(cli.value(optImages));
            img.save(QDir(cli.value(optImages)).filePath(QStringLiteral("%1_%2.png").arg(key, gpu ? QStringLiteral("cuda") : QStringLiteral("cpu"))));
        }
        const double paths = double(size.width()) * size.height() * pt.samples();
        QJsonObject o;
        o[QStringLiteral("scene")] = key;
        o[QStringLiteral("device")] = pt.device();
        o[QStringLiteral("resolveMs")] = resolveMs;
        o[QStringLiteral("setupMs")] = setupMs;
        o[QStringLiteral("samples")] = pt.samples();
        o[QStringLiteral("totalMs")] = ms;
        o[QStringLiteral("msPerSample")] = ms / std::max(1, pt.samples());
        o[QStringLiteral("mPathsPerSec")] = paths / (ms * 1e3);
        scenes.append(o);
        fprintf(stderr, "%-10s [%s] setup %7.1f ms, %d spp in %8.1f ms (%.2f ms/spp, %.1f Mpaths/s), resolve %.1f ms\n", qPrintable(key),
                qPrintable(pt.device()), setupMs, pt.samples(), ms, ms / std::max(1, pt.samples()), paths / (ms * 1e3), resolveMs);
    }
    root[QStringLiteral("pathTracer")] = scenes;
    const QByteArray json = QJsonDocument(root).toJson();
    if (cli.isSet(optOut)) {
        QFile f(cli.value(optOut));
        if (f.open(QIODevice::WriteOnly)) f.write(json);
    }
    fputs(json.constData(), stdout);
    return 0;
}

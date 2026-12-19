// Hydrogenic orbital tests: phase, nodes, normalisation, sampling, isosurfaces.
#include "TestUtil.h"
#include "science/Orbital.h"
#include "science/Volume.h"
#include "science/Nucleus.h"

using namespace forma;

class TestOrbital : public QObject {
    Q_OBJECT
private slots:
    void dxySignAndSymmetry() {
        OrbitalId d{3, 2, -2};
        QCOMPARE(orbitalKey(d), QStringLiteral("3d_xy"));
        const double r = 4.0, z = 0.7;
        QVERIFY(psi(d, {r, r, z}) > 0);
        QVERIFY(psi(d, {-r, r, z}) < 0);
        QVERIFY(psi(d, {r, -r, z}) < 0);
        QVERIFY(psi(d, {-r, -r, z}) > 0);
        // sign changes across x = 0 and across y = 0
        for (double t : {0.5, 2.0, 6.0}) {
            QVERIFY(psi(d, {1e-3, t, 0.2}) * psi(d, {-1e-3, t, 0.2}) < 0);
            QVERIFY(psi(d, {t, 1e-3, 0.2}) * psi(d, {t, -1e-3, 0.2}) < 0);
            QCOMPARE(psi(d, {0.0, t, 0.3}), 0.0);
            QCOMPARE(psi(d, {t, 0.0, 0.3}), 0.0);
        }
        // opposite lobes match exactly: ψ(x,y,z) = ψ(−x,−y,z)
        for (double a : {0.8, 3.1, 7.4}) {
            Vec3 p{a, 0.6 * a, 0.25 * a};
            FORMA_FUZZY(psi(d, p), psi(d, {-p.x, -p.y, p.z}), 1e-15);
            FORMA_FUZZY(psi(d, {-p.x, p.y, p.z}), -psi(d, p), 1e-15);
        }
    }

    void normalisation() {
        for (const OrbitalId& o : allowedOrbitals(4)) {
            double q = normalizationQuadrature(o);
            if (std::abs(q - 1.0) > 1e-6) QFAIL(qPrintable(QStringLiteral("%1: \u222B|\u03C8|\u00B2 = %2").arg(orbitalKey(o)).arg(q, 0, 'g', 12)));
        }
        QCOMPARE(int(allowedOrbitals(4).size()), 1 + 4 + 9 + 16);
        OrbitalGrid g = evaluateGrid({3, 2, -2}, 1.0, 160, enclosingRadius(3, 2, 1.0, 0.999));
        FORMA_FUZZY(g.integral, 1.0, 5e-3);
        FORMA_FUZZY(g.maxAbs, ref("hydrogen")["peak_abs_psi_3dxy"].toDouble(), 0.03 * ref("hydrogen")["peak_abs_psi_3dxy"].toDouble());
    }

    void radialExpectation() {
        QJsonObject er = ref("hydrogen")["expect_r"].toObject();
        for (int n = 1; n <= 4; ++n)
            for (int l = 0; l < n; ++l) {
                // Simpson ∫ R² r³ dr
                const int N = 60000;
                const double rmax = 200.0, h = rmax / N;  // 4s tail still ~1e-6 at r = 80 a0
                double acc = 0;
                for (int i = 0; i <= N; ++i) {
                    double r = i * h, R = radialR(n, l, r);
                    double w = (i == 0 || i == N) ? 1 : (i % 2 ? 4 : 2);
                    acc += w * R * R * r * r * r;
                }
                acc *= h / 3;
                FORMA_FUZZY(acc, er[QStringLiteral("%1%2").arg(n).arg(l)].toDouble(), 1e-6);
            }
    }

    void radialNodes3p4s() {
        auto n3p = radialNodes(3, 1);
        QCOMPARE(int(n3p.size()), 1);
        FORMA_FUZZY(n3p[0], ref("hydrogen")["node_3p"].toDouble(), 1e-9);
        auto n3s = radialNodes(3, 0);
        QJsonArray r3s = ref("hydrogen")["nodes_3s"].toArray();
        QCOMPARE(int(n3s.size()), 2);
        for (int i = 0; i < 2; ++i) FORMA_FUZZY(n3s[i], r3s[i].toDouble(), 1e-9);
        auto n4s = radialNodes(4, 0);
        QJsonArray r4s = ref("hydrogen")["nodes_4s"].toArray();
        QCOMPARE(int(n4s.size()), 3);
        for (int i = 0; i < 3; ++i) FORMA_FUZZY(n4s[i], r4s[i].toDouble(), 1e-8);
        QCOMPARE(int(radialNodes(3, 2).size()), 0);
    }

    void pzNodes() {
        OrbitalId p{3, 1, 0};
        QCOMPARE(orbitalKey(p), QStringLiteral("3p_z"));
        // angular node: the xy plane
        QCOMPARE(psi(p, {2.0, 1.0, 0.0}), 0.0);
        QVERIFY(psi(p, {0.3, 0.2, 2.0}) * psi(p, {0.3, 0.2, -2.0}) < 0);
        // radial node at r = 6 a0: sign flips along +z across r = 6
        QVERIFY(psi(p, {0, 0, 5.9}) * psi(p, {0, 0, 6.1}) < 0);
        auto ns = nodalSurfaces(p);
        int planes = 0, spheres = 0;
        for (const auto& s : ns) {
            if (s.type == NodalSurface::Plane) { ++planes; FORMA_FUZZY(std::abs(s.normal.z), 1.0, 1e-12); }
            if (s.type == NodalSurface::Sphere) { ++spheres; FORMA_FUZZY(s.param, 6.0, 1e-9); }
        }
        QCOMPARE(planes, 1);
        QCOMPARE(spheres, 1);
    }

    void dxyNodalPlanes() {
        auto ns = nodalSurfaces({3, 2, -2});
        QCOMPARE(int(ns.size()), 2);
        bool xPlane = false, yPlane = false;
        for (const auto& s : ns) {
            QCOMPARE(s.type, NodalSurface::Plane);
            if (std::abs(std::abs(s.normal.x) - 1) < 1e-12) xPlane = true;
            if (std::abs(std::abs(s.normal.y) - 1) < 1e-12) yPlane = true;
        }
        QVERIFY(xPlane && yPlane);  // x = 0 and y = 0
        auto dz2 = nodalSurfaces({3, 2, 0});
        QCOMPARE(int(dz2.size()), 1);
        QCOMPARE(dz2[0].type, NodalSurface::Cone);
        FORMA_FUZZY(dz2[0].param, std::acos(1 / std::sqrt(3.0)), 1e-9);
    }

    void orthogonality() {
        // ⟨3d_xy | 3d_x²−y²⟩ = 0 and ⟨2p_x | 2p_y⟩ = 0 on a grid
        auto inner = [](OrbitalId a, OrbitalId b) {
            double half = 30, acc = 0;
            int N = 90;
            double h = 2 * half / N;
            for (int i = 0; i < N; ++i)
                for (int j = 0; j < N; ++j)
                    for (int k = 0; k < N; ++k) {
                        Vec3 p{-half + (i + 0.5) * h, -half + (j + 0.5) * h, -half + (k + 0.5) * h};
                        acc += psi(a, p) * psi(b, p);
                    }
            return acc * h * h * h;
        };
        FORMA_FUZZY(inner({3, 2, -2}, {3, 2, 2}), 0.0, 1e-6);
        FORMA_FUZZY(inner({2, 1, 1}, {2, 1, -1}), 0.0, 1e-6);
        FORMA_FUZZY(inner({2, 1, 1}, {2, 1, 1}), 1.0, 2e-3);
    }

    void reproducibleSamples() {
        OrbitalId d{3, 2, -2};
        auto a = sampleDensity(d, 1.0, 20000, 7);
        auto b = sampleDensity(d, 1.0, 20000, 7);
        QCOMPARE(a.pos.size(), size_t(20000));
        for (size_t i = 0; i < a.pos.size(); ++i) QVERIFY(a.pos[i] == b.pos[i] && a.sign[i] == b.sign[i]);
        double meanR = 0;
        for (size_t i = 0; i < a.pos.size(); ++i) {
            double v = psi(d, a.pos[i]);
            if (v != 0) QCOMPARE(int(a.sign[i]), v > 0 ? 1 : -1);
            meanR += length(a.pos[i]);
        }
        meanR /= a.pos.size();
        FORMA_FUZZY(meanR, ref("hydrogen")["expect_r"].toObject()["32"].toDouble(), 0.15);
        auto c = sampleDensity(d, 1.0, 1000, 8);
        QVERIFY(!(c.pos[0] == a.pos[0]));
    }

    void isosurfaceLobes() {
        OrbitalId d{3, 2, -2};
        double half = enclosingRadius(3, 2, 1.0, 0.999);
        auto grid = sampleFunctionGrid({-half, -half, -half}, {half, half, half}, 72, 72, 72, [&](const Vec3& p) { return psi(d, p); });
        Mesh pos = extractIsosurface(*grid, 0.0020f);
        Mesh neg = extractIsosurface(*grid, -0.0020f);
        QVERIFY(!pos.empty());
        QVERIFY(!neg.empty());
        for (size_t i = 0; i < pos.positions.size(); i += 3) QVERIFY(pos.positions[i] * pos.positions[i + 1] > 0);
        for (size_t i = 0; i < neg.positions.size(); i += 3) QVERIFY(neg.positions[i] * neg.positions[i + 1] < 0);
        // outward normals: point away from the lobe centre (roughly radially outward)
        int outward = 0;
        for (size_t i = 0; i < pos.positions.size(); i += 3) {
            Vec3 p{pos.positions[i], pos.positions[i + 1], pos.positions[i + 2]};
            Vec3 c{std::copysign(4.6, p.x), std::copysign(4.6, p.y), 0};
            Vec3 n{pos.normals[i], pos.normals[i + 1], pos.normals[i + 2]};
            outward += dot(n, p - c) > 0;
        }
        QVERIFY(outward > int(pos.positions.size() / 3 * 0.9));
    }

    void cubeRoundTrip() {
        auto grid = sampleFunctionGrid({-5, -5, -5}, {5, 5, 5}, 12, 13, 14, [](const Vec3& p) { return psi({2, 1, 0}, p / kBohrInAngstrom); });
        grid->atoms.push_back({1, 1.0, {0, 0, 0}});
        QByteArray cube = writeCube(*grid);
        CubeReadResult r = readCube(cube);
        QVERIFY2(r.grid, qPrintable(r.error));
        QCOMPARE(r.grid->n[0], 12);
        QCOMPARE(r.grid->n[2], 14);
        for (int t = 0; t < 3; ++t) FORMA_FUZZY(r.grid->origin[t], grid->origin[t], 1e-5);
        for (size_t i = 0; i < grid->values.size(); ++i) FORMA_FUZZY(r.grid->values[i], grid->values[i], 1e-5 * std::abs(grid->values[i]) + 1e-12);
        QVERIFY(!readCube(QByteArray("garbage\n\n 1 0 0 0\n")).grid);
    }

    void slaterAndNucleus() {
        int n = 0, l = 0;
        FORMA_FUZZY(slaterZeff(14, &n, &l), 4.15, 1e-9);  // Si 3p
        QCOMPARE(n, 3);
        QCOMPARE(l, 1);
        auto nuc = packNucleus(14, 28);
        QCOMPARE(int(nuc.size()), 28);
        int protons = 0;
        for (const auto& x : nuc) protons += x.proton;
        QCOMPARE(protons, 14);
        FORMA_FUZZY(nuclearRadiusFm(28), 1.2 * std::cbrt(28.0), 1e-12);
        QCOMPARE(isotopeLabel(14, 28), QString::fromUtf8("\u00B2\u2078Si"));
    }
};

QTEST_GUILESS_MAIN(TestOrbital)
#include "tst_orbital.moc"

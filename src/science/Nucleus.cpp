#include "Nucleus.h"
#include "core/Elements.h"
#include <algorithm>
#include <map>

namespace forma {
namespace {
struct Iso { int z, a; const char* note; };
// Stable isotopes plus a few well-known radionuclides (light elements and common examples).
const Iso kIsotopes[] = {
    {1, 1, "stable"}, {1, 2, "stable (deuterium)"}, {1, 3, "radioactive, t\u00BD = 12.32 y (tritium)"},
    {2, 3, "stable"}, {2, 4, "stable"}, {3, 6, "stable"}, {3, 7, "stable"}, {4, 9, "stable"}, {5, 10, "stable"}, {5, 11, "stable"},
    {6, 12, "stable"}, {6, 13, "stable"}, {6, 14, "radioactive, t\u00BD = 5700 y"}, {7, 14, "stable"}, {7, 15, "stable"},
    {8, 16, "stable"}, {8, 17, "stable"}, {8, 18, "stable"}, {9, 19, "stable"}, {10, 20, "stable"}, {10, 21, "stable"}, {10, 22, "stable"},
    {11, 23, "stable"}, {12, 24, "stable"}, {12, 25, "stable"}, {12, 26, "stable"}, {13, 27, "stable"},
    {14, 28, "stable"}, {14, 29, "stable"}, {14, 30, "stable"}, {15, 31, "stable"},
    {16, 32, "stable"}, {16, 33, "stable"}, {16, 34, "stable"}, {16, 36, "stable"}, {17, 35, "stable"}, {17, 37, "stable"},
    {18, 36, "stable"}, {18, 38, "stable"}, {18, 40, "stable"}, {19, 39, "stable"}, {19, 40, "radioactive, t\u00BD = 1.25\u00D710\u2079 y"}, {19, 41, "stable"},
    {20, 40, "stable"}, {20, 42, "stable"}, {20, 43, "stable"}, {20, 44, "stable"}, {20, 46, "stable"}, {20, 48, "very long-lived"},
    {26, 54, "stable"}, {26, 56, "stable"}, {26, 57, "stable"}, {26, 58, "stable"}, {29, 63, "stable"}, {29, 65, "stable"},
    {47, 107, "stable"}, {47, 109, "stable"}, {79, 197, "stable"}, {82, 204, "stable"}, {82, 206, "stable"}, {82, 207, "stable"}, {82, 208, "stable"},
    {92, 235, "radioactive, t\u00BD = 7.04\u00D710\u2078 y"}, {92, 238, "radioactive, t\u00BD = 4.47\u00D710\u2079 y"},
};
} // namespace

IsotopeInfo isotopeInfo(int z, int a) {
    IsotopeInfo info{z, a, false, {}};
    for (const Iso& i : kIsotopes)
        if (i.z == z && i.a == a) { info.tabulated = true; info.note = QString::fromUtf8(i.note); return info; }
    if (a == element(z).commonA) info.note = QStringLiteral("most abundant / longest-lived isotope");
    else info.note = QStringLiteral("not in FORMA's isotope table; existence not verified");
    return info;
}

std::vector<int> knownIsotopes(int z) {
    std::vector<int> v;
    for (const Iso& i : kIsotopes) if (i.z == z) v.push_back(i.a);
    if (v.empty() && z >= 1 && z <= kMaxZ) v.push_back(element(z).commonA);
    return v;
}

QString isotopeLabel(int z, int a) {
    static const char16_t sup[10] = {0x2070, 0x00B9, 0x00B2, 0x00B3, 0x2074, 0x2075, 0x2076, 0x2077, 0x2078, 0x2079};
    QString digits = QString::number(a), s;
    for (QChar c : digits) s += QChar(sup[c.digitValue()]);
    return s + elementSymbol(z);
}

double nuclearRadiusFm(int a) { return 1.2 * std::cbrt(double(std::max(a, 1))); }

std::vector<Nucleon> packNucleus(int z, int a) {
    std::vector<Nucleon> out;
    a = std::clamp(a, 1, 300);
    z = std::clamp(z, 0, a);
    // FCC lattice points (spacing ~ nucleon diameter 1.7 fm) sorted by distance from centre.
    const double d = 1.70 / std::sqrt(2.0);
    std::vector<Vec3> pts;
    int R = int(std::ceil(nuclearRadiusFm(a) / d)) + 3;
    for (int i = -R; i <= R; ++i)
        for (int j = -R; j <= R; ++j)
            for (int k = -R; k <= R; ++k)
                if (((i + j + k) & 1) == 0) pts.push_back(Vec3{double(i), double(j), double(k)} * d + Vec3{0.11, 0.07, 0.03});
    std::stable_sort(pts.begin(), pts.end(), [](const Vec3& p, const Vec3& q) { return length2(p) < length2(q); });
    pts.resize(a);
    Vec3 c;
    for (const Vec3& p : pts) c += p;
    c = c / double(a);
    // Interleave protons evenly along the radial order (Bresenham distribution).
    int placed = 0;
    for (int i = 0; i < a; ++i) {
        bool proton = (long long)(i + 1) * z / a > placed;
        if (proton) ++placed;
        out.push_back({pts[i] - c, proton});
    }
    return out;
}

} // namespace forma

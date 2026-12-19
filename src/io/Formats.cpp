#include "Formats.h"
#include "core/Elements.h"
#include "science/Chemistry.h"
#include "science/Crystal.h"
#include <QFileInfo>
#include <QRegularExpression>
#include <QTextStream>
#include <map>

namespace forma {

QStringList supportedImportFilters() {
    return {QStringLiteral("All supported (*.forma *.xyz *.sdf *.mol *.pdb *.cif *.cube *.cub)"),
            QStringLiteral("FORMA project (*.forma)"), QStringLiteral("XYZ (*.xyz)"), QStringLiteral("MDL Molfile / SDF (*.mol *.sdf)"),
            QStringLiteral("Protein Data Bank (*.pdb)"), QStringLiteral("Crystallographic Information File (*.cif)"),
            QStringLiteral("Gaussian Cube (*.cube *.cub)")};
}
QStringList supportedExportFilters() {
    return {QStringLiteral("XYZ (*.xyz)"), QStringLiteral("SDF (*.sdf)"), QStringLiteral("MOL (*.mol)"), QStringLiteral("PDB (*.pdb)"),
            QStringLiteral("CIF (*.cif)")};
}

QString detectFormat(const QString& fileName, const QByteArray& head) {
    QString ext = QFileInfo(fileName).suffix().toLower();
    if (ext == QLatin1String("xyz") || ext == QLatin1String("extxyz")) return QStringLiteral("xyz");
    if (ext == QLatin1String("sdf") || ext == QLatin1String("mol") || ext == QLatin1String("sd")) return QStringLiteral("sdf");
    if (ext == QLatin1String("pdb") || ext == QLatin1String("ent")) return QStringLiteral("pdb");
    if (ext == QLatin1String("cif") || ext == QLatin1String("mmcif")) return QStringLiteral("cif");
    if (ext == QLatin1String("cube") || ext == QLatin1String("cub")) return QStringLiteral("cube");
    if (ext == QLatin1String("forma")) return QStringLiteral("forma");
    if (head.startsWith("PK")) return QStringLiteral("forma");
    if (head.contains("data_") && head.contains("_cell_length")) return QStringLiteral("cif");
    if (head.contains("V2000") || head.contains("V3000")) return QStringLiteral("sdf");
    if (head.startsWith("ATOM  ") || head.startsWith("HETATM") || head.startsWith("HEADER") || head.startsWith("CRYST1")) return QStringLiteral("pdb");
    bool ok = false;
    head.left(head.indexOf('\n')).trimmed().toInt(&ok);
    if (ok) return QStringLiteral("xyz");
    return {};
}

ImportResult importStructure(const QString& fileName, const QByteArray& data, const QString& hint) {
    ImportResult r;
    if (data.size() > kMaxImportBytes) {
        r.error = QStringLiteral("File is %1 MB; the import limit is %2 MB").arg(data.size() >> 20).arg(kMaxImportBytes >> 20);
        return r;
    }
    if (data.isEmpty()) { r.error = QStringLiteral("File is empty"); return r; }
    QString fmt = hint.isEmpty() ? detectFormat(fileName, data.left(4096)) : hint;
    if (fmt == QLatin1String("xyz")) r = readXyz(data);
    else if (fmt == QLatin1String("sdf")) r = readMol(data);
    else if (fmt == QLatin1String("pdb")) r = readPdb(data);
    else if (fmt == QLatin1String("cif")) r = readCif(data);
    else { r.error = QStringLiteral("Unrecognised structure format"); return r; }
    r.format = fmt;
    if (r.structure) {
        if (r.structure->name.isEmpty()) r.structure->name = QFileInfo(fileName).completeBaseName();
        r.structure->sourceFormat = fmt;
        if (int(r.structure->atoms.size()) > kMaxImportAtoms) {
            r.structure.reset();
            r.error = QStringLiteral("More than %1 atoms; not supported").arg(kMaxImportAtoms);
        }
    }
    return r;
}

// ---------------------------------------------------------------- XYZ
ImportResult readXyz(const QByteArray& data) {
    ImportResult r;
    QList<QByteArray> lines = data.split('\n');
    if (lines.size() < 2) { r.error = QStringLiteral("XYZ: missing header lines"); return r; }
    bool ok = false;
    long long n = lines[0].trimmed().toLongLong(&ok);
    if (!ok || n < 1) { r.error = QStringLiteral("XYZ: first line must be the atom count"); return r; }
    if (n > kMaxImportAtoms) { r.error = QStringLiteral("XYZ: atom count %1 exceeds the limit").arg(n); return r; }
    if (lines.size() < n + 2) { r.error = QStringLiteral("XYZ: file declares %1 atoms but has only %2 coordinate lines").arg(n).arg(std::max<qsizetype>(0, lines.size() - 2)); return r; }
    auto s = std::make_shared<Structure>();
    QString comment = QString::fromUtf8(lines[1]).trimmed();
    s->name = comment.left(80);
    // Extended XYZ lattice
    static const QRegularExpression latRe(QStringLiteral("Lattice=\"([^\"]+)\""));
    auto lm = latRe.match(comment);
    for (long long i = 0; i < n; ++i) {
        QList<QByteArray> t = lines[2 + i].simplified().split(' ');
        if (t.size() < 4) { r.error = QStringLiteral("XYZ: line %1 needs an element and three coordinates").arg(i + 3); return r; }
        QString sym = QString::fromUtf8(t[0]);
        int z = elementFromSymbol(sym);
        bool numeric = false;
        int zNum = sym.toInt(&numeric);
        if (numeric) z = (zNum >= 1 && zNum <= kMaxZ) ? zNum : 0;
        if (z == 0) { r.error = QStringLiteral("XYZ: unknown element '%1' on line %2").arg(sym).arg(i + 3); return r; }
        bool ox, oy, oz;
        Atom a;
        a.z = z;
        if (sym.compare(QLatin1String("D"), Qt::CaseInsensitive) == 0) a.isotope = 2;
        if (sym.compare(QLatin1String("T"), Qt::CaseInsensitive) == 0) a.isotope = 3;
        a.pos = {t[1].toDouble(&ox), t[2].toDouble(&oy), t[3].toDouble(&oz)};
        if (!ox || !oy || !oz || !std::isfinite(a.pos.x) || !std::isfinite(a.pos.y) || !std::isfinite(a.pos.z)) {
            r.error = QStringLiteral("XYZ: invalid coordinates on line %1").arg(i + 3);
            return r;
        }
        s->addAtom(a);
    }
    s->finalize();
    if (lm.hasMatch()) {
        QStringList v = lm.captured(1).split(QLatin1Char(' '), Qt::SkipEmptyParts);
        if (v.size() == 9) {
            Vec3 A{v[0].toDouble(), v[1].toDouble(), v[2].toDouble()}, B{v[3].toDouble(), v[4].toDouble(), v[5].toDouble()},
                C{v[6].toDouble(), v[7].toDouble(), v[8].toDouble()};
            CrystalInfo ci;
            ci.cell = Lattice::fromVectors(A, B, C);
            ci.symmetryValid = false;
            ci.symmetryNote = QStringLiteral("Extended XYZ lattice; no symmetry information");
            for (const Atom& a : s->atoms) ci.basis.push_back({a.z, ci.cell.toFractional(a.pos), elementSymbol(a.z), 1.0, 0});
            s->crystal = ci;
            s->kind = StructureKind::Crystal;
            perceivePeriodicBonds(*s, 0.45);
            r.warnings << QStringLiteral("Periodic cell read from extended-XYZ Lattice; space group unknown (P1)");
        }
    }
    if (!s->crystal) perceiveBonds(*s);
    r.warnings << QStringLiteral("XYZ has no connectivity: %1 bonds inferred from covalent radii (labelled \u201cinferred\u201d)").arg(s->bonds.size());
    long long extra = 0;
    for (long long i = n + 2; i < lines.size(); ++i) if (!lines[i].trimmed().isEmpty()) ++extra;
    if (extra > 0) r.warnings << QStringLiteral("Additional frames/lines after the first frame were ignored");
    r.structure = s;
    return r;
}

ExportResult writeXyz(const Structure& s) {
    ExportResult e;
    QByteArray out;
    QTextStream ts(&out);
    ts << s.atoms.size() << "\n";
    QString comment = s.name;
    if (s.crystal) {
        Lattice L = s.crystal->supercell();
        Vec3 a = L.vectorA(), b = L.vectorB(), c = L.vectorC();
        comment = QStringLiteral("Lattice=\"%1 %2 %3 %4 %5 %6 %7 %8 %9\" Properties=species:S:1:pos:R:3 %10")
                      .arg(a.x, 0, 'f', 8).arg(a.y, 0, 'f', 8).arg(a.z, 0, 'f', 8).arg(b.x, 0, 'f', 8).arg(b.y, 0, 'f', 8)
                      .arg(b.z, 0, 'f', 8).arg(c.x, 0, 'f', 8).arg(c.y, 0, 'f', 8).arg(c.z, 0, 'f', 8).arg(s.name);
        e.warnings << QStringLiteral("Space-group symmetry is not stored in XYZ (lattice written as extended-XYZ)");
    }
    ts << comment.replace(QLatin1Char('\n'), QLatin1Char(' ')) << "\n";
    for (const Atom& a : s.atoms)
        ts << elementSymbol(a.z) << QStringLiteral(" %1 %2 %3\n").arg(a.pos.x, 0, 'f', 8).arg(a.pos.y, 0, 'f', 8).arg(a.pos.z, 0, 'f', 8);
    ts.flush();
    e.data = out;
    if (!s.bonds.empty()) e.warnings << QStringLiteral("Bonds and bond orders are not stored in XYZ; they will be re-inferred on import");
    bool charged = std::any_of(s.atoms.begin(), s.atoms.end(), [](const Atom& a) { return a.charge != 0 || a.isotope != 0; });
    if (charged) e.warnings << QStringLiteral("Formal charges and isotopes are not stored in XYZ");
    return e;
}

// ---------------------------------------------------------------- MOL / SDF
static int molChargeCode(int code) {
    switch (code) { case 1: return 3; case 2: return 2; case 3: return 1; case 5: return -1; case 6: return -2; case 7: return -3; default: return 0; }
}
static int molChargeField(int charge) {
    switch (charge) { case 3: return 1; case 2: return 2; case 1: return 3; case -1: return 5; case -2: return 6; case -3: return 7; default: return 0; }
}

ImportResult readMol(const QByteArray& data) {
    ImportResult r;
    QList<QByteArray> lines = data.split('\n');
    for (auto& l : lines) if (l.endsWith('\r')) l.chop(1);
    if (lines.size() < 4) { r.error = QStringLiteral("MOL: header is incomplete"); return r; }
    auto s = std::make_shared<Structure>();
    s->name = QString::fromUtf8(lines[0]).trimmed();
    const QByteArray& counts = lines[3];
    bool v3000 = counts.contains("V3000");
    std::vector<AtomId> ids;
    if (!v3000) {
        bool ok1 = false, ok2 = false;
        int na = counts.mid(0, 3).trimmed().toInt(&ok1);
        int nb = counts.mid(3, 3).trimmed().toInt(&ok2);
        if (!ok1 || !ok2 || na < 0 || nb < 0) { r.error = QStringLiteral("MOL: invalid counts line"); return r; }
        if (lines.size() < 4 + na + nb) { r.error = QStringLiteral("MOL: atom/bond block truncated (expected %1 atoms, %2 bonds)").arg(na).arg(nb); return r; }
        for (int i = 0; i < na; ++i) {
            const QByteArray& l = lines[4 + i];
            if (l.size() < 34) { r.error = QStringLiteral("MOL: atom line %1 too short").arg(i + 1); return r; }
            Atom a;
            bool ox, oy, oz;
            a.pos = {l.mid(0, 10).trimmed().toDouble(&ox), l.mid(10, 10).trimmed().toDouble(&oy), l.mid(20, 10).trimmed().toDouble(&oz)};
            if (!ox || !oy || !oz) { r.error = QStringLiteral("MOL: bad coordinates on atom %1").arg(i + 1); return r; }
            QString sym = QString::fromUtf8(l.mid(31, 3)).trimmed();
            a.z = elementFromSymbol(sym);
            if (sym == QLatin1String("D")) a.isotope = 2;
            if (sym == QLatin1String("T")) a.isotope = 3;
            if (a.z == 0) {
                if (sym == QLatin1String("R#") || sym == QLatin1String("A") || sym == QLatin1String("Q") || sym == QLatin1String("*")) {
                    r.warnings << QStringLiteral("Query/R-group atom '%1' (atom %2) is unsupported and was imported as a dummy").arg(sym).arg(i + 1);
                } else { r.error = QStringLiteral("MOL: unknown element '%1'").arg(sym); return r; }
            }
            if (l.size() >= 36) {
                int massDiff = l.mid(34, 2).trimmed().toInt();
                if (massDiff && a.z) a.isotope = element(a.z).commonA + massDiff;
            }
            if (l.size() >= 39) a.charge = molChargeCode(l.mid(36, 3).trimmed().toInt());
            if (l.size() >= 42) a.parity = l.mid(39, 3).trimmed().toInt();
            ids.push_back(s->addAtom(a));
        }
        for (int i = 0; i < nb; ++i) {
            const QByteArray& l = lines[4 + na + i];
            int a1 = l.mid(0, 3).trimmed().toInt(), a2 = l.mid(3, 3).trimmed().toInt(), t = l.mid(6, 3).trimmed().toInt();
            int st = l.size() >= 12 ? l.mid(9, 3).trimmed().toInt() : 0;
            if (a1 < 1 || a2 < 1 || a1 > na || a2 > na || a1 == a2) { r.error = QStringLiteral("MOL: bond %1 references invalid atoms").arg(i + 1); return r; }
            BondOrder o = t == 2 ? BondOrder::Double : t == 3 ? BondOrder::Triple : t == 4 ? BondOrder::Aromatic : BondOrder::Single;
            if (t > 4) r.warnings << QStringLiteral("Query bond type %1 imported as single").arg(t);
            BondId bid = s->addBond(ids[a1 - 1], ids[a2 - 1], o, false);
            s->bonds.back().stereo = st;
            (void)bid;
        }
        bool chgSeen = false;
        for (int i = 4 + na + nb; i < lines.size(); ++i) {
            const QByteArray& l = lines[i];
            if (l.startsWith("M  END") || l.startsWith("$$$$")) break;
            if (l.startsWith("M  CHG") || l.startsWith("M  ISO")) {
                QList<QByteArray> t = l.mid(6).simplified().split(' ');
                int cnt = t.value(0).toInt();
                if (l.startsWith("M  CHG") && !chgSeen) {
                    for (Atom& a : s->atoms) a.charge = 0;  // M CHG supersedes atom-block charges
                    chgSeen = true;
                }
                for (int k = 0; k < cnt && 2 + 2 * k < t.size(); ++k) {
                    int idx = t[1 + 2 * k].toInt(), val = t[2 + 2 * k].toInt();
                    if (idx >= 1 && idx <= na) {
                        if (l.startsWith("M  CHG")) s->atoms[idx - 1].charge = val;
                        else s->atoms[idx - 1].isotope = val;
                    }
                }
            } else if (l.startsWith("M  RAD")) {
                r.warnings << QStringLiteral("Radical (M  RAD) annotations are preserved only as unpaired valence");
            }
        }
    } else {
        bool inAtom = false, inBond = false;
        std::map<int, AtomId> idxMap;
        for (int i = 4; i < lines.size(); ++i) {
            QByteArray l = lines[i];
            if (l.startsWith("M  END")) break;
            if (!l.startsWith("M  V30 ")) continue;
            QByteArray body = l.mid(7).trimmed();
            if (body.startsWith("BEGIN ATOM")) { inAtom = true; continue; }
            if (body.startsWith("END ATOM")) { inAtom = false; continue; }
            if (body.startsWith("BEGIN BOND")) { inBond = true; continue; }
            if (body.startsWith("END BOND")) { inBond = false; continue; }
            QList<QByteArray> t = body.simplified().split(' ');
            if (inAtom && t.size() >= 5) {
                Atom a;
                a.z = elementFromSymbol(QString::fromUtf8(t[1]));
                if (!a.z) { r.error = QStringLiteral("MOL V3000: unknown element '%1'").arg(QString::fromUtf8(t[1])); return r; }
                a.pos = {t[2].toDouble(), t[3].toDouble(), t[4].toDouble()};
                for (int k = 6; k < t.size(); ++k) {
                    if (t[k].startsWith("CHG=")) a.charge = t[k].mid(4).toInt();
                    if (t[k].startsWith("MASS=")) a.isotope = t[k].mid(5).toInt();
                    if (t[k].startsWith("CFG=")) a.parity = t[k].mid(4).toInt();
                }
                idxMap[t[0].toInt()] = s->addAtom(a);
            } else if (inBond && t.size() >= 4) {
                int ty = t[1].toInt();
                auto ia = idxMap.find(t[2].toInt()), ib = idxMap.find(t[3].toInt());
                if (ia == idxMap.end() || ib == idxMap.end()) { r.error = QStringLiteral("MOL V3000: bond references unknown atom"); return r; }
                BondOrder o = ty == 2 ? BondOrder::Double : ty == 3 ? BondOrder::Triple : ty == 4 ? BondOrder::Aromatic : BondOrder::Single;
                s->addBond(ia->second, ib->second, o, false);
                for (int k = 4; k < t.size(); ++k) if (t[k].startsWith("CFG=")) {
                    int c = t[k].mid(4).toInt();
                    s->bonds.back().stereo = c == 1 ? 1 : c == 3 ? 6 : c == 2 ? 4 : 0;
                }
            }
        }
        if (s->atoms.empty()) { r.error = QStringLiteral("MOL V3000: no atoms found"); return r; }
    }
    s->finalize();
    bool all2d = std::all_of(s->atoms.begin(), s->atoms.end(), [](const Atom& a) { return std::abs(a.pos.z) < 1e-4; });
    if (all2d && s->atoms.size() > 2) r.warnings << QStringLiteral("Coordinates are 2D (z = 0); use Build \u25B8 Generate 3D to embed");
    int records = data.count("$$$$");
    if (records > 1) r.warnings << QStringLiteral("SDF contains %1 records; the first was imported").arg(records);
    r.structure = s;
    return r;
}

ExportResult writeMol(const Structure& s, bool sdf) {
    ExportResult e;
    QByteArray out;
    QTextStream ts(&out);
    ts << s.name.left(80) << "\n";
    ts << "  FORMA   3D                             0.00000     0.00000\n";
    ts << "Written by FORMA 1.0\n";
    std::map<AtomId, int> idx;
    for (int i = 0; i < int(s.atoms.size()); ++i) idx[s.atoms[i].id] = i + 1;
    int nb = 0;
    for (const Bond& b : s.bonds) if (!b.periodic()) ++nb;
    if (s.atoms.size() > 999 || nb > 999) {
        ts << "  0  0  0     0  0            999 V3000\n";
        ts << "M  V30 BEGIN CTAB\n";
        ts << "M  V30 COUNTS " << s.atoms.size() << " " << nb << " 0 0 0\n";
        ts << "M  V30 BEGIN ATOM\n";
        for (int i = 0; i < int(s.atoms.size()); ++i) {
            const Atom& a = s.atoms[i];
            ts << "M  V30 " << (i + 1) << " " << elementSymbol(a.z) << QStringLiteral(" %1 %2 %3 0").arg(a.pos.x, 0, 'f', 4).arg(a.pos.y, 0, 'f', 4).arg(a.pos.z, 0, 'f', 4);
            if (a.charge) ts << " CHG=" << a.charge;
            if (a.isotope) ts << " MASS=" << a.isotope;
            if (a.parity) ts << " CFG=" << a.parity;
            ts << "\n";
        }
        ts << "M  V30 END ATOM\nM  V30 BEGIN BOND\n";
        int k = 1;
        for (const Bond& b : s.bonds) {
            if (b.periodic()) continue;
            int t = b.order == BondOrder::Double ? 2 : b.order == BondOrder::Triple ? 3 : b.order == BondOrder::Aromatic ? 4 : 1;
            ts << "M  V30 " << k++ << " " << t << " " << idx[b.a] << " " << idx[b.b];
            if (b.stereo == 1) ts << " CFG=1";
            else if (b.stereo == 6) ts << " CFG=3";
            else if (b.stereo == 4) ts << " CFG=2";
            ts << "\n";
        }
        ts << "M  V30 END BOND\nM  V30 END CTAB\n";
    } else {
        ts << QStringLiteral("%1%2  0  0  0  0  0  0  0  0999 V2000\n").arg(int(s.atoms.size()), 3).arg(nb, 3);
        for (const Atom& a : s.atoms) {
            QString sym = elementSymbol(a.z);
            ts << QStringLiteral("%1%2%3 %4 0%5%6  0  0  0  0  0  0  0  0  0\n")
                      .arg(a.pos.x, 10, 'f', 4).arg(a.pos.y, 10, 'f', 4).arg(a.pos.z, 10, 'f', 4)
                      .arg(sym, -3).arg(molChargeField(a.charge), 3).arg(a.parity, 3);
        }
        for (const Bond& b : s.bonds) {
            if (b.periodic()) continue;
            int t = b.order == BondOrder::Double ? 2 : b.order == BondOrder::Triple ? 3 : b.order == BondOrder::Aromatic ? 4 : 1;
            ts << QStringLiteral("%1%2%3%4\n").arg(idx[b.a], 3).arg(idx[b.b], 3).arg(t, 3).arg(b.stereo, 3);
        }
        std::vector<std::pair<int, int>> chg, iso;
        for (int i = 0; i < int(s.atoms.size()); ++i) {
            if (s.atoms[i].charge) chg.push_back({i + 1, s.atoms[i].charge});
            if (s.atoms[i].isotope) iso.push_back({i + 1, s.atoms[i].isotope});
        }
        auto block = [&](const char* tag, const std::vector<std::pair<int, int>>& v) {
            for (size_t k = 0; k < v.size(); k += 8) {
                size_t n = std::min<size_t>(8, v.size() - k);
                ts << tag << QStringLiteral("%1").arg(int(n), 3);
                for (size_t q = 0; q < n; ++q) ts << QStringLiteral(" %1 %2").arg(v[k + q].first, 3).arg(v[k + q].second, 3);
                ts << "\n";
            }
        };
        block("M  CHG", chg);
        block("M  ISO", iso);
    }
    ts << "M  END\n";
    if (sdf) {
        ts << "> <FORMA_FORMULA>\n" << s.formula() << "\n\n";
        ts << "$$$$\n";
    }
    ts.flush();
    e.data = out;
    if (s.crystal) e.warnings << QStringLiteral("Unit cell and periodic bonds are not representable in MOL/SDF; %1 periodic bonds omitted")
                                     .arg(std::count_if(s.bonds.begin(), s.bonds.end(), [](const Bond& b) { return b.periodic(); }));
    if (std::any_of(s.atoms.begin(), s.atoms.end(), [](const Atom& a) { return a.occupancy != 1.0; }))
        e.warnings << QStringLiteral("Partial occupancies are not stored in MOL/SDF");
    return e;
}

// ---------------------------------------------------------------- PDB
ImportResult readPdb(const QByteArray& data) {
    ImportResult r;
    auto s = std::make_shared<Structure>();
    std::map<int, AtomId> serialMap;
    QList<QByteArray> lines = data.split('\n');
    bool sawModel = false, modelDone = false;
    std::optional<CellParams> cryst;
    QString sg;
    int conect = 0;
    std::vector<std::pair<int, int>> conectPairs;
    for (QByteArray l : lines) {
        if (l.endsWith('\r')) l.chop(1);
        if (l.startsWith("MODEL")) { if (sawModel) modelDone = true; sawModel = true; continue; }
        if (l.startsWith("ENDMDL")) { modelDone = true; continue; }
        if (l.startsWith("HEADER") && s->name.isEmpty()) s->name = QString::fromUtf8(l.mid(10, 40)).trimmed();
        if (l.startsWith("COMPND") && s->name.isEmpty()) s->name = QString::fromUtf8(l.mid(10)).trimmed();
        if (l.startsWith("CRYST1") && l.size() >= 54) {
            CellParams p{l.mid(6, 9).trimmed().toDouble(), l.mid(15, 9).trimmed().toDouble(), l.mid(24, 9).trimmed().toDouble(),
                         l.mid(33, 7).trimmed().toDouble(), l.mid(40, 7).trimmed().toDouble(), l.mid(47, 7).trimmed().toDouble()};
            if (Lattice::validParams(p) && !(p.a == 1 && p.b == 1 && p.c == 1)) cryst = p;
            sg = QString::fromUtf8(l.mid(55, 11)).trimmed();
        }
        if ((l.startsWith("ATOM  ") || l.startsWith("HETATM")) && !modelDone) {
            if (l.size() < 54) { r.error = QStringLiteral("PDB: ATOM record too short"); return r; }
            char alt = l.size() > 16 ? l[16] : ' ';
            if (alt != ' ' && alt != 'A') continue;  // keep first alternate location
            Atom a;
            a.hetero = l.startsWith("HETATM");
            int serial = l.mid(6, 5).trimmed().toInt();
            a.atomName = QString::fromUtf8(l.mid(12, 4)).trimmed();
            a.resName = QString::fromUtf8(l.mid(17, 3)).trimmed();
            a.chain = QString::fromUtf8(l.mid(21, 1)).trimmed();
            a.resSeq = l.mid(22, 4).trimmed().toInt();
            bool ox, oy, oz;
            a.pos = {l.mid(30, 8).trimmed().toDouble(&ox), l.mid(38, 8).trimmed().toDouble(&oy), l.mid(46, 8).trimmed().toDouble(&oz)};
            if (!ox || !oy || !oz) { r.error = QStringLiteral("PDB: bad coordinates for atom serial %1").arg(serial); return r; }
            if (l.size() >= 60) a.occupancy = l.mid(54, 6).trimmed().toDouble();
            QString el = l.size() >= 78 ? QString::fromUtf8(l.mid(76, 2)).trimmed() : QString();
            if (el.isEmpty()) {
                QString nm = a.atomName;
                nm.remove(QRegularExpression(QStringLiteral("[0-9]")));
                el = nm.left(a.hetero ? 2 : 1);
                if (!elementFromSymbol(el)) el = nm.left(1);
                r.warnings << QStringLiteral("Element column missing; elements inferred from atom names");
            }
            a.z = elementFromSymbol(el);
            if (!a.z) { r.error = QStringLiteral("PDB: unknown element '%1'").arg(el); return r; }
            if (l.size() >= 80) {
                QByteArray c = l.mid(78, 2).trimmed();
                if (c.size() == 2) a.charge = (c[1] == '-' ? -1 : 1) * (c[0] - '0');
            }
            a.label = a.atomName;
            serialMap[serial] = s->addAtom(a);
            if (int(s->atoms.size()) > kMaxImportAtoms) { r.error = QStringLiteral("PDB: too many atoms"); return r; }
        }
        if (l.startsWith("CONECT")) {
            int a0 = l.mid(6, 5).trimmed().toInt();
            for (int k = 0; k < 4; ++k) {
                int b = l.mid(11 + 5 * k, 5).trimmed().toInt();
                if (b > 0) conectPairs.push_back({a0, b});
            }
            ++conect;
        }
    }
    if (s->atoms.empty()) { r.error = QStringLiteral("PDB: no ATOM/HETATM records"); return r; }
    s->finalize();
    // Explicit CONECT bonds first, then infer the rest by distance.
    perceiveBonds(*s);
    for (auto& [a, b] : conectPairs) {
        auto ia = serialMap.find(a), ib = serialMap.find(b);
        if (ia == serialMap.end() || ib == serialMap.end()) continue;
        if (const Bond* bd = s->findBond(ia->second, ib->second)) {
            const_cast<Bond*>(bd)->inferred = false;
        } else {
            s->addBond(ia->second, ib->second, BondOrder::Single, false);
            s->finalize();
        }
    }
    s->finalize();
    s->connectivityInferred = conect == 0;
    bool protein = std::any_of(s->atoms.begin(), s->atoms.end(), [](const Atom& a) { return !a.hetero && a.atomName == QLatin1String("CA"); });
    if (protein) s->kind = StructureKind::Biomolecule;
    r.warnings << QStringLiteral("PDB bonds inferred from distances%1; bond orders unknown (shown as single)")
                      .arg(conect ? QStringLiteral(" plus %1 CONECT records").arg(conect) : QString());
    if (sawModel) r.warnings << QStringLiteral("Only the first MODEL was imported");
    if (cryst) r.warnings << QStringLiteral("CRYST1 cell %1 recorded as metadata (structure treated as non-periodic)").arg(sg);
    r.structure = s;
    return r;
}

ExportResult writePdb(const Structure& s) {
    ExportResult e;
    QByteArray out;
    QTextStream ts(&out);
    ts << "REMARK   1 WRITTEN BY FORMA 1.0\n";
    if (s.crystal) {
        CellParams p = s.crystal->supercell().params();
        ts << QStringLiteral("CRYST1%1%2%3%4%5%6 P 1           1\n").arg(p.a, 9, 'f', 3).arg(p.b, 9, 'f', 3).arg(p.c, 9, 'f', 3)
                  .arg(p.alpha, 7, 'f', 2).arg(p.beta, 7, 'f', 2).arg(p.gamma, 7, 'f', 2);
        e.warnings << QStringLiteral("Space group written as P 1 (all supercell sites listed)");
    }
    if (s.atoms.size() > 99999) e.warnings << QStringLiteral("More than 99 999 atoms: serial numbers wrap");
    std::map<AtomId, int> serial;
    int k = 1;
    for (const Atom& a : s.atoms) {
        serial[a.id] = k;
        QString name = a.atomName.isEmpty() ? elementSymbol(a.z) + QString::number(k % 1000) : a.atomName;
        QString nm = name.size() < 4 && elementSymbol(a.z).size() == 1 ? QStringLiteral(" ") + name : name;
        QString chg = a.charge ? QStringLiteral("%1%2").arg(std::abs(a.charge)).arg(a.charge > 0 ? '+' : '-') : QStringLiteral("  ");
        ts << QStringLiteral("%1%2 %3 %4 %5%6    %7%8%9%10%11          %12%13\n")
                  .arg(a.hetero || a.resName.isEmpty() ? QStringLiteral("HETATM") : QStringLiteral("ATOM  "))
                  .arg(k % 100000, 5).arg(nm.left(4), -4).arg((a.resName.isEmpty() ? QStringLiteral("UNL") : a.resName).left(3), 3)
                  .arg(a.chain.isEmpty() ? QStringLiteral("A") : a.chain.left(1)).arg(a.resSeq ? a.resSeq : 1, 4)
                  .arg(a.pos.x, 8, 'f', 3).arg(a.pos.y, 8, 'f', 3).arg(a.pos.z, 8, 'f', 3).arg(a.occupancy, 6, 'f', 2).arg(0.0, 6, 'f', 2)
                  .arg(elementSymbol(a.z).toUpper(), 2).arg(chg);
        ++k;
    }
    std::map<int, std::vector<int>> conect;
    for (const Bond& b : s.bonds) {
        if (b.periodic()) continue;
        conect[serial[b.a]].push_back(serial[b.b]);
        conect[serial[b.b]].push_back(serial[b.a]);
    }
    for (auto& [a, list] : conect)
        for (size_t i = 0; i < list.size(); i += 4) {
            ts << QStringLiteral("CONECT%1").arg(a, 5);
            for (size_t j = i; j < std::min(list.size(), i + 4); ++j) ts << QStringLiteral("%1").arg(list[j], 5);
            ts << "\n";
        }
    ts << "END\n";
    ts.flush();
    e.data = out;
    if (std::any_of(s.bonds.begin(), s.bonds.end(), [](const Bond& b) { return b.order != BondOrder::Single && b.order != BondOrder::Unknown; }))
        e.warnings << QStringLiteral("Bond orders are not stored in PDB (CONECT records list connectivity only)");
    if (std::any_of(s.atoms.begin(), s.atoms.end(), [](const Atom& a) { return a.isotope; }))
        e.warnings << QStringLiteral("Isotope labels are not stored in PDB");
    return e;
}

} // namespace forma

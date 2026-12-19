#include "Formats.h"
#include "core/Elements.h"
#include "science/Crystal.h"
#include <gemmi/cif.hpp>
#include <gemmi/smcif.hpp>
#include <gemmi/version.hpp>
#include <QRegularExpression>
#include <QTextStream>

namespace forma {

QString gemmiVersionString() { return QStringLiteral(GEMMI_VERSION); }

ImportResult readCif(const QByteArray& data) {
    ImportResult r;
    try {
        gemmi::cif::Document doc = gemmi::cif::read_memory(data.constData(), size_t(data.size()), "input.cif");
        gemmi::cif::Block* block = nullptr;
        for (gemmi::cif::Block& b : doc.blocks)
            if (b.find_value("_cell_length_a")) { block = &b; break; }
        if (!block) {
            for (gemmi::cif::Block& b : doc.blocks)
                if (b.find_loop("_atom_site.id").length() > 0) {
                    r.error = QStringLiteral("This looks like an mmCIF macromolecular file; import it as PDB for now");
                    return r;
                }
            r.error = QStringLiteral("CIF has no block with _cell_length_a (not a crystal structure)");
            return r;
        }
        gemmi::SmallStructure st = gemmi::make_small_structure_from_block(*block);
        if (st.sites.empty()) { r.error = QStringLiteral("CIF block '%1' lists no atom sites").arg(QString::fromStdString(block->name)); return r; }
        CellParams p{st.cell.a, st.cell.b, st.cell.c, st.cell.alpha, st.cell.beta, st.cell.gamma};
        QString why;
        if (!Lattice::validParams(p, &why)) { r.error = QStringLiteral("CIF cell is invalid: %1").arg(why); return r; }
        CrystalInfo ci;
        ci.cell = Lattice(p);
        if (st.spacegroup) {
            ci.spaceGroup = QString::fromStdString(st.spacegroup->xhm());
            ci.spaceGroupNumber = st.spacegroup->number;
            ci.symmetryValid = true;
            ci.symmetryNote = QStringLiteral("Space group from CIF (%1)").arg(QString::fromStdString(st.spacegroup->xhm()));
        } else {
            ci.spaceGroup.clear();
            ci.symmetryValid = false;
            ci.symmetryNote = QStringLiteral("Space group not recognised; sites used as listed (P1)");
            r.warnings << QStringLiteral("Space group not recognised from the CIF; symmetry expansion used listed operators only");
        }
        auto all = st.get_all_unit_cell_sites();
        bool partial = false;
        for (const auto& site : all) {
            int z = int(site.element.ordinal());
            if (z < 1 || z > kMaxZ) {
                z = elementFromSymbol(QString::fromStdString(site.type_symbol).left(2));
                if (!z) { r.error = QStringLiteral("CIF site '%1' has an unknown element").arg(QString::fromStdString(site.label)); return r; }
            }
            gemmi::Fractional f = site.fract.wrap_to_unit();
            BasisSite b;
            b.z = z;
            b.frac = {f.x, f.y, f.z};
            for (int a = 0; a < 3; ++a) if (b.frac[a] >= 1.0 - 1e-9) b.frac[a] = 0;  // keep sites in [0,1)
            b.label = QString::fromStdString(site.label);
            b.occupancy = site.occ;
            b.charge = site.charge;
            if (site.occ < 1.0) partial = true;
            ci.basis.push_back(b);
        }
        if (int(ci.basis.size()) > kMaxImportAtoms) { r.error = QStringLiteral("CIF expands to too many sites"); return r; }
        auto s = buildSupercell(ci, QString::fromStdString(st.name));
        if (s->name.isEmpty()) s->name = QStringLiteral("Crystal");
        s->sourceFormat = QStringLiteral("cif");
        if (partial) r.warnings << QStringLiteral("Partial occupancies retained as metadata; each partially occupied site is displayed once");
        r.warnings << QStringLiteral("%1 asymmetric-unit sites expanded to %2 sites in the conventional cell; bonds inferred from covalent radii")
                          .arg(st.sites.size()).arg(ci.basis.size());
        r.structure = s;
    } catch (const std::exception& ex) {
        r.error = QStringLiteral("CIF parse error: %1").arg(QString::fromUtf8(ex.what()));
    }
    return r;
}

ExportResult writeCif(const Structure& s) {
    ExportResult e;
    QByteArray out;
    QTextStream ts(&out);
    QString block = s.name.isEmpty() ? QStringLiteral("forma") : s.name;
    block.replace(QRegularExpression(QStringLiteral("[^A-Za-z0-9_]")), QStringLiteral("_"));
    ts << "# Written by FORMA 1.0\n";
    ts << "data_" << block << "\n";
    Lattice L;
    bool writeConventional = false;
    if (s.crystal) {
        const CrystalInfo& c = *s.crystal;
        // If the supercell is an unedited replication of the basis, write the conventional cell.
        size_t expected = c.basis.size() * size_t(c.rep[0]) * c.rep[1] * c.rep[2];
        writeConventional = expected == s.atoms.size();
        L = writeConventional ? c.cell : c.supercell();
        if (c.symmetryValid && !c.spaceGroup.isEmpty())
            ts << "_forma_original_space_group '" << c.spaceGroup << "'\n";
    } else {
        Box3 b = s.bounds(3.0);
        Vec3 sz = b.size();
        L = Lattice(CellParams{std::max(sz.x, 1.0), std::max(sz.y, 1.0), std::max(sz.z, 1.0), 90, 90, 90});
        e.warnings << QStringLiteral("Non-periodic structure written inside an orthogonal bounding box cell");
    }
    CellParams p = L.params();
    ts << QStringLiteral("_cell_length_a %1\n_cell_length_b %2\n_cell_length_c %3\n").arg(p.a, 0, 'f', 6).arg(p.b, 0, 'f', 6).arg(p.c, 0, 'f', 6);
    ts << QStringLiteral("_cell_angle_alpha %1\n_cell_angle_beta %2\n_cell_angle_gamma %3\n").arg(p.alpha, 0, 'f', 4).arg(p.beta, 0, 'f', 4).arg(p.gamma, 0, 'f', 4);
    ts << "_symmetry_space_group_name_H-M 'P 1'\n_symmetry_Int_Tables_number 1\n";
    ts << "loop_\n_symmetry_equiv_pos_as_xyz\n'x, y, z'\n";
    ts << "loop_\n_atom_site_label\n_atom_site_type_symbol\n_atom_site_fract_x\n_atom_site_fract_y\n_atom_site_fract_z\n_atom_site_occupancy\n";
    Vec3 originShift;
    if (!s.crystal) originShift = s.bounds(3.0).lo;
    int k = 1;
    auto writeSite = [&](int z, const Vec3& f, double occ, const QString& label) {
        QString lab = label.isEmpty() ? elementSymbol(z) + QString::number(k) : label + QString::number(k);
        ts << QStringLiteral("%1 %2 %3 %4 %5 %6\n").arg(lab, elementSymbol(z)).arg(f.x, 0, 'f', 6).arg(f.y, 0, 'f', 6).arg(f.z, 0, 'f', 6).arg(occ, 0, 'f', 4);
        ++k;
    };
    if (s.crystal && writeConventional) {
        for (const BasisSite& b : s.crystal->basis) writeSite(b.z, b.frac, b.occupancy, elementSymbol(b.z));
    } else {
        for (const Atom& a : s.atoms) {
            Vec3 f = L.toFractional(a.pos - originShift);
            for (int t = 0; t < 3; ++t) f[t] -= std::floor(f[t]);
            writeSite(a.z, f, a.occupancy, elementSymbol(a.z));
        }
    }
    ts.flush();
    e.data = out;
    e.warnings << QStringLiteral("Written in P 1 with all sites listed (symmetry expanded); bonds are not stored in CIF");
    if (s.crystal && !writeConventional) e.warnings << QStringLiteral("Edited supercell written as a P 1 supercell");
    return e;
}

} // namespace forma

#include "ChemRDKit.h"
#include "core/Elements.h"

#ifdef FORMA_HAVE_RDKIT
#include <ForceField/ForceField.h>
#include <GraphMol/CIPLabeler/CIPLabeler.h>
#include <GraphMol/Conformer.h>
#include <GraphMol/DistGeomHelpers/Embedder.h>
#include <GraphMol/ForceFieldHelpers/MMFF/AtomTyper.h>
#include <GraphMol/ForceFieldHelpers/MMFF/Builder.h>
#include <GraphMol/ForceFieldHelpers/UFF/AtomTyper.h>
#include <GraphMol/ForceFieldHelpers/UFF/Builder.h>
#include <GraphMol/GraphMol.h>
#include <GraphMol/MolOps.h>
#include <GraphMol/SmilesParse/SmilesParse.h>
#include <GraphMol/SmilesParse/SmilesWrite.h>
#include <RDGeneral/RDLog.h>
#include <RDGeneral/versions.h>
#endif

namespace forma {

#ifdef FORMA_HAVE_RDKIT
namespace {

struct LogSilencer {
    LogSilencer() { boost::logging::disable_logs("rdApp.*"); }
};
void silence() { static LogSilencer s; }

std::unique_ptr<RDKit::RWMol> toRWMol(const Structure& s, std::vector<AtomId>& idOf, bool kekuleAromatic) {
    auto m = std::make_unique<RDKit::RWMol>();
    idOf.clear();
    std::unordered_map<AtomId, unsigned> idx;
    auto* conf = new RDKit::Conformer(unsigned(s.atoms.size()));
    for (const Atom& a : s.atoms) {
        auto* at = new RDKit::Atom(a.z);
        at->setFormalCharge(a.charge);
        if (a.isotope) at->setIsotope(a.isotope);
        at->setNoImplicit(true);  // FORMA structures carry explicit hydrogens
        unsigned i = m->addAtom(at, false, true);
        idx[a.id] = i;
        idOf.push_back(a.id);
        conf->setAtomPos(i, RDGeom::Point3D(a.pos.x, a.pos.y, a.pos.z));
    }
    for (const Bond& b : s.bonds) {
        if (b.periodic()) continue;
        RDKit::Bond::BondType t = RDKit::Bond::SINGLE;
        switch (b.order) {
        case BondOrder::Double: t = RDKit::Bond::DOUBLE; break;
        case BondOrder::Triple: t = RDKit::Bond::TRIPLE; break;
        case BondOrder::Aromatic: t = kekuleAromatic ? RDKit::Bond::AROMATIC : RDKit::Bond::AROMATIC; break;
        default: break;
        }
        unsigned bi = m->addBond(idx[b.a], idx[b.b], t) - 1;
        if (t == RDKit::Bond::AROMATIC) {
            m->getBondWithIdx(bi)->setIsAromatic(true);
            m->getAtomWithIdx(idx[b.a])->setIsAromatic(true);
            m->getAtomWithIdx(idx[b.b])->setIsAromatic(true);
        }
    }
    conf->set3D(true);
    m->addConformer(conf, true);
    return m;
}

std::shared_ptr<Structure> fromMol(const RDKit::ROMol& mol, const QString& name) {
    auto s = std::make_shared<Structure>();
    s->name = name;
    s->kind = StructureKind::Molecule;
    const RDKit::Conformer& conf = mol.getConformer();
    std::vector<AtomId> ids;
    for (const RDKit::Atom* at : mol.atoms()) {
        Atom a;
        a.z = int(at->getAtomicNum());
        a.charge = at->getFormalCharge();
        a.isotope = int(at->getIsotope());
        const RDGeom::Point3D& p = conf.getAtomPos(at->getIdx());
        a.pos = {p.x, p.y, p.z};
        a.label = elementSymbol(a.z);
        ids.push_back(s->addAtom(a));
    }
    for (const RDKit::Bond* b : mol.bonds()) {
        BondOrder o = BondOrder::Single;
        switch (b->getBondType()) {
        case RDKit::Bond::DOUBLE: o = BondOrder::Double; break;
        case RDKit::Bond::TRIPLE: o = BondOrder::Triple; break;
        case RDKit::Bond::AROMATIC: o = BondOrder::Aromatic; break;
        default: break;
        }
        s->addBond(ids[b->getBeginAtomIdx()], ids[b->getEndAtomIdx()], o, false);
    }
    s->finalize();
    return s;
}

} // namespace
#endif

bool rdkitAvailable() {
#ifdef FORMA_HAVE_RDKIT
    return true;
#else
    return false;
#endif
}

QString rdkitVersionString() {
#ifdef FORMA_HAVE_RDKIT
    return QString::fromLatin1(RDKit::rdkitVersion);
#else
    return QStringLiteral("not built");
#endif
}

SmilesBuild buildFromSmiles(const QString& smiles, uint64_t seed, bool optimize) {
    SmilesBuild r;
#ifdef FORMA_HAVE_RDKIT
    silence();
    QString t = smiles.trimmed();
    if (t.isEmpty()) { r.error = QStringLiteral("Enter a SMILES string"); return r; }
    if (t.size() > 2000) { r.error = QStringLiteral("SMILES longer than 2000 characters is not supported interactively"); return r; }
    try {
        std::unique_ptr<RDKit::RWMol> m(RDKit::SmilesToMol(t.toStdString()));
        if (!m) { r.error = QStringLiteral("Invalid SMILES (could not parse or sanitize)"); return r; }
        if (m->getNumAtoms() > 500) { r.error = QStringLiteral("Molecules above 500 heavy atoms are not embedded interactively"); return r; }
        r.canonicalSmiles = QString::fromStdString(RDKit::MolToSmiles(*m));
        RDKit::MolOps::addHs(*m);
        RDKit::DGeomHelpers::EmbedParameters params = RDKit::DGeomHelpers::ETKDGv3;
        params.randomSeed = int(seed & 0x7fffffff);
        int cid = RDKit::DGeomHelpers::EmbedMolecule(*m, params);
        if (cid < 0) { r.error = QStringLiteral("3D embedding failed (ETKDGv3); the structure may be too strained"); return r; }
        if (optimize) {
            RDKit::MMFF::MMFFMolProperties props(*m);
            if (props.isValid()) {
                std::unique_ptr<ForceFields::ForceField> ff(RDKit::MMFF::constructForceField(*m, &props));
                ff->initialize();
                int notConv = ff->minimize(2000);
                r.warnings << QStringLiteral("Geometry: ETKDGv3 embedding (seed %1) + MMFF94 minimisation (%2)").arg(seed).arg(notConv ? "not fully converged" : "converged");
            } else {
                r.warnings << QStringLiteral("Geometry: ETKDGv3 embedding only (MMFF94 parameters unavailable for this molecule)");
            }
        }
        RDKit::RWMol kek(*m);
        RDKit::MolOps::Kekulize(kek, true);
        r.structure = fromMol(kek, t.left(40));
        r.structure->sourceFormat = QStringLiteral("smiles");
    } catch (const std::exception& ex) {
        r.error = QStringLiteral("RDKit error: %1").arg(QString::fromUtf8(ex.what()));
    }
#else
    Q_UNUSED(smiles); Q_UNUSED(seed); Q_UNUSED(optimize);
    r.error = QStringLiteral("SMILES building requires RDKit, which is not included in this build");
#endif
    return r;
}

SanitizeReport sanitizeCheck(const Structure& s) {
    SanitizeReport r;
#ifdef FORMA_HAVE_RDKIT
    silence();
    r.available = true;
    if (s.isPeriodic()) { r.ok = true; r.problems << QStringLiteral("Periodic crystals are not valence-checked"); return r; }
    std::vector<AtomId> ids;
    try {
        auto m = toRWMol(s, ids, true);
        unsigned failed = 0;
        RDKit::MolOps::sanitizeMol(*m, failed, RDKit::MolOps::SANITIZE_ALL);
        r.ok = true;
        r.canonicalSmiles = QString::fromStdString(RDKit::MolToSmiles(*m));
        RDKit::MolOps::assignStereochemistryFrom3D(*m);
        RDKit::CIPLabeler::assignCIPLabels(*m);
        for (const RDKit::Atom* at : m->atoms()) {
            std::string code;
            if (at->getPropIfPresent(RDKit::common_properties::_CIPCode, code)) {
                r.cip.push_back({ids[at->getIdx()], QString::fromStdString(code)});
                ++r.stereocenters;
            }
        }
    } catch (const std::exception& ex) {
        r.ok = false;
        r.problems << QString::fromUtf8(ex.what());
    }
#else
    Q_UNUSED(s);
#endif
    return r;
}

RelaxResult relaxStructure(const Structure& s, const RelaxOptions& opt, const std::atomic<bool>* cancel,
                           const std::function<void(double)>& progress) {
    RelaxResult r;
    r.method = opt.method;
#ifdef FORMA_HAVE_RDKIT
    silence();
    if (s.isPeriodic()) { r.error = QStringLiteral("Force-field relaxation of periodic crystals is not supported; original retained"); return r; }
    if (s.atoms.size() > 20000) { r.error = QStringLiteral("Relaxation is limited to 20 000 atoms interactively"); return r; }
    std::vector<AtomId> ids;
    try {
        auto m = toRWMol(s, ids, true);
        unsigned failed = 0;
        RDKit::MolOps::sanitizeMol(*m, failed, RDKit::MolOps::SANITIZE_ALL);
        std::unique_ptr<ForceFields::ForceField> ff;
        std::unique_ptr<RDKit::MMFF::MMFFMolProperties> props;
        if (opt.method.startsWith(QLatin1String("MMFF"))) {
            props = std::make_unique<RDKit::MMFF::MMFFMolProperties>(*m, opt.method == QLatin1String("MMFF94s") ? "MMFF94s" : "MMFF94");
            if (!props->isValid()) {
                r.error = QStringLiteral("%1 parameters are unavailable for this structure (atom typing failed, e.g. unusual valence or "
                                         "missing bond orders). The original geometry is retained; try UFF.").arg(opt.method);
                return r;
            }
            ff.reset(RDKit::MMFF::constructForceField(*m, props.get(), 100.0, -1, false));
        } else {
            auto [params, all] = RDKit::UFF::getAtomTypes(*m);
            if (!all) { r.error = QStringLiteral("UFF parameters are missing for at least one atom; original geometry retained"); return r; }
            ff.reset(RDKit::UFF::constructForceField(*m, 100.0, -1, false));
            r.method = QStringLiteral("UFF");
        }
        ff->initialize();
        std::unordered_map<AtomId, int> idx;
        for (int i = 0; i < int(ids.size()); ++i) idx[ids[i]] = i;
        for (AtomId f : opt.frozen) if (idx.count(f)) ff->fixedPoints().push_back(idx[f]);
        for (const Atom& a : s.atoms) if (a.frozen && idx.count(a.id)) ff->fixedPoints().push_back(idx[a.id]);
        r.energyBefore = ff->calcEnergy();
        const int chunk = 25;
        int notConverged = 1;
        while (r.iterations < opt.maxIterations) {
            if (cancel && cancel->load()) { r.cancelled = true; r.error = QStringLiteral("Relaxation cancelled; original geometry retained"); return r; }
            notConverged = ff->minimize(chunk, opt.forceTol, opt.energyTol);
            r.iterations += chunk;
            if (progress) progress(std::min(1.0, double(r.iterations) / opt.maxIterations));
            if (!notConverged) break;
        }
        r.converged = !notConverged;
        r.energyAfter = ff->calcEnergy();
        auto out = std::make_shared<Structure>(s);
        const RDKit::Conformer& conf = m->getConformer();
        double sq = 0;
        for (int i = 0; i < int(out->atoms.size()); ++i) {
            const RDGeom::Point3D& p = conf.getAtomPos(i);
            Vec3 np{p.x, p.y, p.z};
            sq += length2(np - out->atoms[i].pos);
            out->atoms[i].pos = np;
        }
        out->finalize();
        r.rmsd = std::sqrt(sq / std::max<size_t>(1, out->atoms.size()));
        r.result = out;
        r.ok = true;
    } catch (const std::exception& ex) {
        r.error = QStringLiteral("Relaxation failed: %1. Original geometry retained.").arg(QString::fromUtf8(ex.what()));
    }
#else
    Q_UNUSED(s); Q_UNUSED(opt); Q_UNUSED(cancel); Q_UNUSED(progress);
    r.error = QStringLiteral("Force-field relaxation requires RDKit, which is not included in this build");
#endif
    return r;
}

std::shared_ptr<Structure> addHydrogensRDKit(const Structure& s, int* added, QString* error) {
#ifdef FORMA_HAVE_RDKIT
    silence();
    std::vector<AtomId> ids;
    try {
        auto m = toRWMol(s, ids, true);
        for (RDKit::Atom* at : m->atoms()) at->setNoImplicit(false);
        unsigned failed = 0;
        RDKit::MolOps::sanitizeMol(*m, failed, RDKit::MolOps::SANITIZE_ALL);
        unsigned before = m->getNumAtoms();
        RDKit::MolOps::addHs(*m, false, true);
        unsigned after = m->getNumAtoms();
        auto out = std::make_shared<Structure>(s);
        const RDKit::Conformer& conf = m->getConformer();
        for (unsigned i = before; i < after; ++i) {
            const RDKit::Atom* h = m->getAtomWithIdx(i);
            Atom a;
            a.z = 1;
            const RDGeom::Point3D& p = conf.getAtomPos(i);
            a.pos = {p.x, p.y, p.z};
            a.label = QStringLiteral("H");
            AtomId hid = out->addAtom(a);
            for (const RDKit::Bond* b : m->atomBonds(h)) {
                unsigned other = b->getOtherAtomIdx(i);
                if (other < ids.size()) out->addBond(ids[other], hid, BondOrder::Single, false);
            }
        }
        out->finalize();
        if (added) *added = int(after - before);
        return out;
    } catch (const std::exception& ex) {
        if (error) *error = QString::fromUtf8(ex.what());
        return nullptr;
    }
#else
    Q_UNUSED(s); Q_UNUSED(added);
    if (error) *error = QStringLiteral("RDKit not available");
    return nullptr;
#endif
}

} // namespace forma

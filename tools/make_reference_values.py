"""Independent reference values for FORMA's C++ tests (development only).

Usage: .deps/venv/Scripts/python tools/make_reference_values.py

Values come from Gemmi's Python bindings, RDKit and plain NumPy -- never from
FORMA's own code -- so the C++ tests compare against an independent oracle.
Output: tests/data/reference_values.json
"""
from __future__ import annotations

import itertools
import json
import math
from pathlib import Path

import gemmi
import numpy as np
from rdkit import Chem
from rdkit.Chem import Descriptors, rdMolTransforms as T
from scipy import integrate

ROOT = Path(__file__).resolve().parents[1]
SAMPLES = ROOT / "resources" / "samples"
OUT = ROOT / "tests" / "data" / "reference_values.json"


def triclinic() -> dict:
    cell = gemmi.UnitCell(5.0, 6.0, 7.0, 80.0, 95.0, 110.0)
    hkls = [(1, 0, 0), (0, 1, 0), (0, 0, 1), (1, 1, 1), (1, -2, 3), (2, 1, -1)]
    M = np.array(cell.orth.mat.tolist())  # columns = a, b, c in Cartesian (a || x, b in xy)
    Minv = np.linalg.inv(M)
    out = {
        "params": [5.0, 6.0, 7.0, 80.0, 95.0, 110.0],
        "volume": cell.volume,
        "direct": M.tolist(),
        "d": {"".join(map(str, h)): cell.calculate_d(list(h)) for h in hkls},
        "normals": {},
    }
    for h in hkls:
        g = Minv.T @ np.array(h, dtype=float)  # reciprocal vector (no 2pi)
        out["normals"]["".join(map(str, h))] = (g / np.linalg.norm(g)).tolist()
    st = gemmi.read_small_structure(str(SAMPLES / "triclinic_test.cif"))
    f1 = np.array([0.05, 0.10, 0.15])
    f2 = np.array([0.95, 0.85, 0.90])
    direct = float(np.linalg.norm(M @ (f2 - f1)))
    best = min(float(np.linalg.norm(M @ (f2 - f1 + np.array(s)))) for s in itertools.product(range(-3, 4), repeat=3))
    out["c1c2_direct"] = direct
    out["c1c2_minimum_image"] = best
    out["gemmi_min_image"] = cell.find_nearest_image(st.sites[0].orth(cell), st.sites[1].orth(cell), gemmi.Asu.Any).dist()
    return out


def silicon() -> dict:
    st = gemmi.read_small_structure(str(SAMPLES / "silicon.cif"))
    sites = st.get_all_unit_cell_sites()
    a = st.cell.a
    return {
        "a": a,
        "sites_per_cell": len(sites),
        "spacegroup": st.spacegroup.hm,
        "d111": st.cell.calculate_d([1, 1, 1]),
        "d220": st.cell.calculate_d([2, 2, 0]),
        "nn_distance": a * math.sqrt(3) / 4,
        "operations": len(list(st.spacegroup.operations())),
    }


def nacl() -> dict:
    st = gemmi.read_small_structure(str(SAMPLES / "nacl.cif"))
    sites = st.get_all_unit_cell_sites()
    counts = {}
    for s in sites:
        counts[s.element.name] = counts.get(s.element.name, 0) + 1
    return {"sites_per_cell": len(sites), "counts": counts, "nn_distance": st.cell.a / 2}


def molecule(name: str) -> dict:
    mol = Chem.MolFromMolFile(str(SAMPLES / f"{name}.sdf"), removeHs=False)
    conf = mol.GetConformer()
    out = {
        "atoms": mol.GetNumAtoms(),
        "bonds": mol.GetNumBonds(),
        "formula": Chem.rdMolDescriptors.CalcMolFormula(mol),
        "mass": Descriptors.MolWt(mol),
    }
    if name == "ethanol":
        # heavy atoms are 0 (C), 1 (C), 2 (O) in the generated file
        out["d_c0_c1"] = T.GetBondLength(conf, 0, 1)
        out["d_c1_o2"] = T.GetBondLength(conf, 1, 2)
        out["angle_c0_c1_o2"] = T.GetAngleDeg(conf, 0, 1, 2)
        hs = [a.GetIdx() for a in mol.GetAtomWithIdx(2).GetNeighbors() if a.GetAtomicNum() == 1]
        hc = [a.GetIdx() for a in mol.GetAtomWithIdx(0).GetNeighbors() if a.GetAtomicNum() == 1]
        out["dihedral_h_c0_c1_o2"] = {"atoms": [hc[0], 0, 1, 2], "value": T.GetDihedralDeg(conf, hc[0], 0, 1, 2)}
        out["dihedral_c0_c1_o2_h"] = {"atoms": [0, 1, 2, hs[0]], "value": T.GetDihedralDeg(conf, 0, 1, 2, hs[0])}
    return out


def hydrogen() -> dict:
    # Analytical facts used by the orbital tests (no FORMA code involved).
    # 3p radial function R31 ∝ (4 - rho) rho e^{-rho/2}, rho = 2r/3  -> node at r = 6 a0
    # 3s nodes: r = (9 ± 3√3)/2 ; 4s nodes from roots of 24 - 36 rho + 12 rho^2 - rho^3 (rho = r/2)
    roots4s = sorted(float(r.real) * 2 for r in np.roots([-1, 12, -36, 24]))
    # <r> for hydrogen: (3n^2 - l(l+1)) / 2
    exp_r = {f"{n}{l}": (3 * n * n - l * (l + 1)) / 2 for n in range(1, 5) for l in range(n)}
    # numerical check of normalisation of R_32 by scipy quadrature
    def R32(r):
        return (4 / (81 * math.sqrt(30))) * r * r * math.exp(-r / 3)
    norm32 = integrate.quad(lambda r: R32(r) ** 2 * r * r, 0, np.inf)[0]
    # 3d_xy peak |psi| on a dense grid in the xy plane (z = 0) -> sets a sensible isovalue scale
    xs = np.linspace(-15, 15, 1200)  # even count: no sample at the nucleus
    X, Y = np.meshgrid(xs, xs)
    r = np.sqrt(X * X + Y * Y) + 1e-300
    Rv = (4 / (81 * math.sqrt(30))) * r * r * np.exp(-r / 3)
    Yxy = math.sqrt(15 / (4 * math.pi)) * X * Y / (r * r)
    peak = float(np.max(np.abs(Rv * Yxy)))
    return {
        "node_3p": 6.0,
        "nodes_3s": [(9 - 3 * math.sqrt(3)) / 2, (9 + 3 * math.sqrt(3)) / 2],
        "nodes_4s": roots4s,
        "expect_r": exp_r,
        "norm_R32": norm32,
        "peak_abs_psi_3dxy": peak,
        "bohr_angstrom": 0.529177210544,
    }


def main() -> None:
    OUT.parent.mkdir(parents=True, exist_ok=True)
    data = {
        "generator": f"gemmi {gemmi.__version__}, RDKit {Chem.rdBase.rdkitVersion}, numpy {np.__version__}",
        "triclinic": triclinic(),
        "silicon": silicon(),
        "nacl": nacl(),
        "ethanol": molecule("ethanol"),
        "conformer": molecule("conformer"),
        "hydrogen": hydrogen(),
    }
    OUT.write_text(json.dumps(data, indent=2))
    print(json.dumps(data, indent=2)[:3000])


if __name__ == "__main__":
    main()

"""Side-by-side comparisons of FORMA captures against the approved reference designs.

Writes docs/screenshots/compare/NN-name.png (reference left, FORMA right, both scaled
to the same height) and compare/metrics.json with simple layout metrics measured from
both images (dark-shell coverage, mean luminance). The reference pixels appear only in
these comparison sheets, never in the application.
"""
import json
import sys
from pathlib import Path

from PIL import Image, ImageDraw, ImageFont, ImageStat

PAIRS = [
    ("01-silicon.png", "01-silicon_1586x992_100pct.png"),
    ("02-conformer.png", "02-conformer_1586x992_100pct.png"),
    ("03-orbital.png", "03-orbital_1586x992_100pct.png"),
    ("04-salt.png", "04-salt_1586x992_100pct.png"),
    ("05-ethanol.png", "05-ethanol_1586x992_100pct.png"),
    ("06-hydrogen.png", "06-hydrogen-3pz_1586x992_100pct.png"),
]


def font(size):
    for name in ("segoeui.ttf", "arial.ttf"):
        try:
            return ImageFont.truetype(name, size)
        except OSError:
            pass
    return ImageFont.load_default()


def metrics(img):
    g = img.convert("L")
    stat = ImageStat.Stat(g)
    w, h = g.size
    # fraction of the top 5 % (title/menu bar) that is close to the shell colour #191C21
    top = img.convert("RGB").crop((0, 0, w, max(1, h // 20))).resize((200, 10))
    px = list(top.get_flattened_data() if hasattr(top, "get_flattened_data") else top.getdata())
    shell = sum(1 for r, gg, b in px if abs(r - 0x19) < 14 and abs(gg - 0x1C) < 14 and abs(b - 0x21) < 14) / len(px)
    return {"size": [w, h], "meanLuminance": round(stat.mean[0], 2), "topBarShellFraction": round(shell, 3)}


def main(root):
    root = Path(root)
    refs = root / "docs" / "references"
    shots = root / "docs" / "screenshots"
    out = shots / "compare"
    out.mkdir(parents=True, exist_ok=True)
    report = {}
    f_title = font(22)
    for ref_name, shot_name in PAIRS:
        ref_p, shot_p = refs / ref_name, shots / shot_name
        if not ref_p.exists() or not shot_p.exists():
            print("missing", ref_p if not ref_p.exists() else shot_p)
            continue
        ref = Image.open(ref_p).convert("RGB")
        shot = Image.open(shot_p).convert("RGB")
        h = 992
        ref_s = ref.resize((round(ref.width * h / ref.height), h), Image.LANCZOS)
        shot_s = shot.resize((round(shot.width * h / shot.height), h), Image.LANCZOS)
        gap, band = 24, 44
        sheet = Image.new("RGB", (ref_s.width + gap + shot_s.width, h + band), (14, 16, 19))
        sheet.paste(ref_s, (0, band))
        sheet.paste(shot_s, (ref_s.width + gap, band))
        d = ImageDraw.Draw(sheet)
        d.text((12, 10), f"Reference design: {ref_name}", fill=(179, 186, 198), font=f_title)
        d.text((ref_s.width + gap + 12, 10), f"FORMA capture: {shot_name}", fill=(240, 242, 245), font=f_title)
        name = ref_name.replace(".png", "_compare.png")
        sheet.save(out / name, optimize=True)
        report[ref_name] = {"capture": shot_name, "reference": metrics(ref), "forma": metrics(shot)}
        print("wrote", out / name)
    (out / "metrics.json").write_text(json.dumps(report, indent=2), encoding="utf-8")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1] if len(sys.argv) > 1 else Path(__file__).resolve().parents[1]))

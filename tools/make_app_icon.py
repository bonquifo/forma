"""Rasterise the FORMA application mark (same geometry as resources/icons/forma-app.svg) into packaging/forma.ico."""
from pathlib import Path
from PIL import Image, ImageDraw

ROOT = Path(__file__).resolve().parents[1]
SS = 4  # supersampling


def render(size: int) -> Image.Image:
    s = size * SS / 256.0
    img = Image.new("RGBA", (size * SS, size * SS), (0, 0, 0, 0))
    d = ImageDraw.Draw(img)
    d.rounded_rectangle([8 * s, 8 * s, 248 * s, 248 * s], radius=52 * s, fill=(0x19, 0x1C, 0x21, 255),
                        outline=(0x39, 0x3E, 0x47, 255), width=max(1, round(3 * s)))
    pts = [(76, 56), (194, 56), (175, 84), (107, 84), (107, 110), (173, 110), (154, 138), (107, 138), (107, 200), (76, 200)]
    d.polygon([(x * s, y * s) for x, y in pts], fill=(0x9B, 0xAD, 0xFF, 255))
    return img.resize((size, size), Image.LANCZOS)


def main() -> None:
    sizes = [16, 20, 24, 32, 40, 48, 64, 128, 256]
    imgs = [render(n) for n in sizes]
    out = ROOT / "packaging" / "forma.ico"
    imgs[-1].save(out, format="ICO", sizes=[(n, n) for n in sizes], append_images=imgs[:-1])
    render(512).save(ROOT / "packaging" / "forma-512.png")
    print(out)


if __name__ == "__main__":
    main()

"""ボス戦のロックオン表示（BossLockOnMarker）のテクスチャを焼いて Resources/Textures/ に出力する。

    lockon_chevron.dds : 下（中心）を指す細い三角。上に置いた時に中心を指す向き。回して上下左右に置く
    lockon_ring.dds    : 中心の細い輪

形は白、縁は黒。ゲーム側で色を掛ける（白 → 好きな色、黒の縁は黒のまま）ので、
明るい空や氷の上でも縁で見分けられる。4 倍の大きさで描いて縮め、ふちをなめらかにする。
出力は BC7_UNORM_SRGB＋ミップ（他の UI テクスチャと同じ）。中間 PNG は一時フォルダ。

    py tools\\Python\\gen_lockon_textures.py                 # Project フォルダで実行
    py tools\\Python\\gen_lockon_textures.py --preview out   # 確認用 PNG も out\\ に残す
"""
import argparse
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

from PIL import Image, ImageDraw

TEXCONV = Path("externals/texconv/Texconv.exe")
OUTPUT_DIR = Path("Resources/Textures")
SUPERSAMPLE = 4          # この倍率で描いてから縮める
SIZE = 128               # 出力の画素数（正方形）
WHITE = (255, 255, 255, 255)
BLACK = (0, 0, 0, 255)

# 三角：上辺の幅・高さ（画像の大きさに対する割合）と、黒い縁の太さ [出力の画素]
CHEVRON_WIDTH = 0.90
CHEVRON_HEIGHT = 0.60
CHEVRON_OUTLINE = 9.0
# 輪：外側の半径（画像の半分に対する割合）、白い線の太さと黒い縁の太さ [出力の画素]
RING_RADIUS = 0.86
RING_STROKE = 22.0
RING_OUTLINE = 6.0


def make_chevron():
    s = SIZE * SUPERSAMPLE
    img = Image.new("RGBA", (s, s), (0, 0, 0, 0))
    d = ImageDraw.Draw(img)
    half_w = s * CHEVRON_WIDTH * 0.5
    top = s * (0.5 - CHEVRON_HEIGHT * 0.5)
    bottom = s * (0.5 + CHEVRON_HEIGHT * 0.5)
    cx = s * 0.5
    outer = [(cx - half_w, top), (cx + half_w, top), (cx, bottom)]
    d.polygon(outer, fill=BLACK)
    # 縁の分だけ内側に縮めた三角を白で塗る（重心へ寄せる）
    gx = cx
    gy = (top + top + bottom) / 3.0
    o = CHEVRON_OUTLINE * SUPERSAMPLE
    # 重心から各辺までの距離（内接円の半径）で縮める割合を決める
    side = ((half_w * 2.0) ** 2) ** 0.5
    slant = (half_w ** 2 + (bottom - top) ** 2) ** 0.5
    area = half_w * (bottom - top)
    inradius = 2.0 * area / (side + 2.0 * slant)
    k = max(0.0, (inradius - o) / inradius)
    inner = [(gx + (x - gx) * k, gy + (y - gy) * k) for x, y in outer]
    d.polygon(inner, fill=WHITE)
    return img.resize((SIZE, SIZE), Image.LANCZOS)


def make_ring():
    s = SIZE * SUPERSAMPLE
    img = Image.new("RGBA", (s, s), (0, 0, 0, 0))
    d = ImageDraw.Draw(img)
    c = s * 0.5
    r_out = c * RING_RADIUS
    stroke = RING_STROKE * SUPERSAMPLE
    outline = RING_OUTLINE * SUPERSAMPLE
    # 黒い帯（白い線＋両側の縁）→ 白い線の順に重ねる
    r0 = r_out
    d.ellipse([c - r0, c - r0, c + r0, c + r0], outline=BLACK, width=int(stroke + outline * 2.0))
    r1 = r_out - outline
    d.ellipse([c - r1, c - r1, c + r1, c + r1], outline=WHITE, width=int(stroke))
    return img.resize((SIZE, SIZE), Image.LANCZOS)


RECIPES = {
    "lockon_chevron": make_chevron,
    "lockon_ring": make_ring,
}


def main(argv):
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--preview", type=str, default="", help="確認用 PNG を残すフォルダ")
    ap.add_argument("--no-dds", action="store_true", help="DDS を書かない（見た目だけ確認）")
    args = ap.parse_args(argv)

    with tempfile.TemporaryDirectory() as tmp:
        for name, make in RECIPES.items():
            png = Path(tmp) / f"{name}.png"
            make().save(png)
            if args.preview:
                Path(args.preview).mkdir(parents=True, exist_ok=True)
                shutil.copyfile(png, Path(args.preview) / f"{name}.png")
            if args.no_dds:
                continue
            cmd = [
                str(TEXCONV), "-nologo", "-y",
                "-f", "BC7_UNORM_SRGB",
                "-srgb",          # PNG を sRGB として読み、そのまま sRGB で書く（色を持ち上げない）
                "-dx10",          # pack_assets は DXT10 ヘッダ前提
                "-m", "0",
                "-sepalpha",      # α を色と分けてミップを作る（縁が黒くにじまないように）
                "-o", str(OUTPUT_DIR),
                str(png),
            ]
            result = subprocess.run(cmd, capture_output=True, text=True)
            if result.returncode != 0:
                print(f"[ERROR] texconv failed (exit {result.returncode})")
                print(result.stdout)
                print(result.stderr)
                return 1
            print(f"wrote {OUTPUT_DIR / (name + '.dds')} ({SIZE}x{SIZE})")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))

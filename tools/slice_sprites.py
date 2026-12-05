"""Turns a green-screen sprite sheet into individual transparent PNG sprites.

    python tools/slice_sprites.py <sheet.png> <fighter_id> <name1,name2,...> [--ref-pose NAME]

* chroma-keys the #00FF00 background (soft alpha + green spill removal)
* removes thin grid/divider lines
* finds each figure as a connected component and orders them row by row, left to right
* scales every figure so that the reference pose (default: first pose) is REF_HEIGHT px tall
* pads each sprite so the anchor (between the feet / under the hips) is exactly at the
  bottom centre of the image -> the game draws it with its bottom-centre on the floor line.
Output: assets/fighters/<fighter_id>/<name>.png
"""
import os
import sys

import numpy as np
from PIL import Image
from scipy import ndimage

REF_HEIGHT = 440          # px height of the reference (standing) pose in the output textures
ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..")


def key_green(rgb):
    r, g, b = (rgb[..., i].astype(np.float32) for i in range(3))
    greenness = g - np.maximum(r, b)
    alpha = np.clip(1.0 - (greenness - 25.0) / 70.0, 0.0, 1.0)
    # spill suppression: pull green down to the max of red/blue on foreground pixels
    g2 = np.where(g > np.maximum(r, b), np.maximum(r, b) + (g - np.maximum(r, b)) * 0.15, g)
    out = np.stack([r, g2, b, alpha * 255.0], axis=-1)
    return np.clip(out, 0, 255).astype(np.uint8)


def remove_lines(rgba):
    # Divider lines are thin, dark and run (almost) the whole width/height of the sheet.
    a = rgba[..., 3] > 128
    lum = rgba[..., :3].astype(np.float32).mean(axis=-1)
    dark = a & (lum < 90)
    h, w = a.shape
    rows = dark.mean(axis=1) > 0.85
    cols = dark.mean(axis=0) > 0.85
    for y in np.where(rows)[0]:
        for dy in range(-2, 3):
            if 0 <= y + dy < h:
                rgba[y + dy, :, 3] = 0
    for x in np.where(cols)[0]:
        for dx in range(-2, 3):
            if 0 <= x + dx < w:
                rgba[:, x + dx, 3] = 0
    return rgba


def find_figures(rgba, count):
    mask = rgba[..., 3] > 110
    grown = ndimage.binary_dilation(mask, iterations=5)
    labels, n = ndimage.label(grown)
    sizes = ndimage.sum(mask, labels, range(1, n + 1))
    order = np.argsort(sizes)[::-1]
    keep = [int(i) + 1 for i in order[:count] if sizes[i] > sizes[order[0]] * 0.05]
    if len(keep) < count:
        raise SystemExit(f"found only {len(keep)} figures, expected {count}")
    boxes = []
    for lab in keep:
        ys, xs = np.where(labels == lab)
        boxes.append((lab, xs.min(), ys.min(), xs.max(), ys.max()))
    # rows: cluster by the feet line (bottom edge) - robust for lying figures
    boxes.sort(key=lambda b: b[4])
    h = rgba.shape[0]
    rows, current = [], [boxes[0]]
    for b in boxes[1:]:
        prev_c = np.mean([c[4] for c in current])
        if abs(b[4] - prev_c) > h * 0.2:
            rows.append(current)
            current = [b]
        else:
            current.append(b)
    rows.append(current)
    ordered = [b for row in rows for b in sorted(row, key=lambda b: (b[1] + b[3]) / 2)]
    return labels, ordered


def anchor_x(alpha, lying):
    h, w = alpha.shape
    ys, xs = np.where(alpha > 128)
    if lying:
        return (xs.min() + xs.max()) / 2.0
    feet = ys.max()
    height = feet - ys.min()
    band = (ys > feet - height * 0.62) & (ys < feet - height * 0.42)   # hips / shorts
    return float(np.median(xs[band])) if band.any() else (xs.min() + xs.max()) / 2.0


def main():
    if len(sys.argv) < 4:
        print(__doc__)
        sys.exit(1)
    sheet, fid, names = sys.argv[1], sys.argv[2], sys.argv[3].split(",")
    ref = names[0]
    if "--ref-pose" in sys.argv:
        ref = sys.argv[sys.argv.index("--ref-pose") + 1]
    rgb = np.array(Image.open(sheet).convert("RGB"))
    rgba = remove_lines(key_green(rgb))
    # morphological opening drops 1-3 px wide leftovers (partial divider lines, specks)
    solid = ndimage.binary_opening(rgba[..., 3] > 60, structure=np.ones((5, 5)))
    solid = ndimage.binary_dilation(solid, iterations=1)
    rgba[..., 3] = np.where(solid, rgba[..., 3], 0)
    labels, boxes = find_figures(rgba, len(names))

    crops = {}
    for name, (lab, x0, y0, x1, y1) in zip(names, boxes):
        sub = rgba[y0:y1 + 1, x0:x1 + 1].copy()
        own = ndimage.binary_dilation(labels[y0:y1 + 1, x0:x1 + 1] == lab, iterations=2)
        sub[..., 3] = np.where(own, sub[..., 3], 0)
        crops[name] = sub

    ref_alpha = crops[ref][..., 3]
    ys = np.where(ref_alpha > 128)[0]
    scale = REF_HEIGHT / float(ys.max() - ys.min())

    out_dir = os.path.join(ROOT, "assets", "fighters", fid)
    os.makedirs(out_dir, exist_ok=True)
    for name, sub in crops.items():
        if name.startswith("_"):
            continue                          # unwanted extra figure on the sheet
        img = Image.fromarray(sub, "RGBA")
        img = img.resize((max(1, round(img.width * scale)), max(1, round(img.height * scale))),
                         Image.LANCZOS)
        arr = np.array(img)
        alpha = arr[..., 3]
        ys, xs = np.where(alpha > 40)
        arr = arr[: ys.max() + 1]            # feet on the bottom edge
        ax = anchor_x(arr[..., 3], lying=(name == "knockdown"))
        half = int(np.ceil(max(ax, arr.shape[1] - ax))) + 2
        canvas = np.zeros((arr.shape[0] + 2, half * 2, 4), np.uint8)
        off = int(round(half - ax))
        canvas[: arr.shape[0], off: off + arr.shape[1]] = arr
        Image.fromarray(canvas, "RGBA").save(os.path.join(out_dir, name + ".png"))
        print(f"{fid}/{name}.png  {canvas.shape[1]}x{canvas.shape[0]}")


if __name__ == "__main__":
    main()

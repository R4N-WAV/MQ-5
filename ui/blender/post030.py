"""Photographic finishing for the panel030 layers: the last step that keeps the render from looking like CG.

    python3 post030.py <dir>        (edits panel030.jpg and the sprite strips in place; run once per render)

* fine luminance grain with a little chroma noise (a camera sensor, not a shader), seeded, so a rebuild is repeatable
* low-frequency tone blotches like uneven anodising and handling, a few percent at most
* a gentle light falloff toward the lower right (the key light is upper left) and a faint vignette
Sprites get the same grain at lower strength; their alpha (contact shadows) is untouched.
"""
import os, sys
import numpy as np
from PIL import Image, ImageFilter

def smooth_noise(h, w, scale, rng):
    small = rng.standard_normal((max(2, h // scale), max(2, w // scale))).astype(np.float32)
    im = Image.fromarray(((small - small.min()) / (np.ptp(small) + 1e-6) * 255).astype(np.uint8), "L")
    im = im.resize((w, h), Image.BICUBIC).filter(ImageFilter.GaussianBlur(scale / 3))
    a = np.asarray(im).astype(np.float32) / 255.0
    return (a - a.mean()) / (a.std() + 1e-6)

def grain(rgb, rng, amount, chroma):
    h, w, _ = rgb.shape
    lum = rng.standard_normal((h, w, 1)).astype(np.float32) * amount
    col = rng.standard_normal((h, w, 3)).astype(np.float32) * amount * chroma
    # grain is stronger in the shadows (as on a real sensor), weaker on highlights
    lvl = rgb.mean(axis=2, keepdims=True)
    return rgb + (lum + col) * (1.15 - 0.6 * lvl)

def panel(path):
    rng = np.random.default_rng(3030)
    im = np.asarray(Image.open(path).convert("RGB")).astype(np.float32) / 255.0
    h, w, _ = im.shape
    blot = 1.0 + 0.035 * smooth_noise(h, w, 220, rng) + 0.02 * smooth_noise(h, w, 60, rng)
    yy, xx = np.mgrid[0:h, 0:w].astype(np.float32)
    fall = 1.0 - 0.10 * ((xx / w) * 0.6 + (yy / h) * 0.4)              # key light from the upper left
    vig = 1.0 - 0.06 * (((xx / w - 0.5) * 2) ** 2 + ((yy / h - 0.5) * 2) ** 2) / 2
    out = im * (blot * fall * vig)[..., None]
    out = grain(out, rng, 0.010, 0.35)
    Image.fromarray(np.clip(out * 255 + 0.5, 0, 255).astype(np.uint8), "RGB").save(path, quality=93, subsampling=0)

def sprite(path, seed):
    rng = np.random.default_rng(seed)
    im = np.asarray(Image.open(path).convert("RGBA")).astype(np.float32) / 255.0
    rgb, a = im[..., :3], im[..., 3:]
    rgb = grain(rgb, rng, 0.008, 0.3)
    rgb = np.where(a > 0.02, rgb, 0.0)   # transparent pixels stay clean (and compress)
    out = np.concatenate([np.clip(rgb, 0, 1), a], axis=2)
    Image.fromarray((out * 255 + 0.5).astype(np.uint8), "RGBA").save(path, optimize=True)

if __name__ == "__main__":
    d = sys.argv[1]
    if os.path.exists(os.path.join(d, "panel030.jpg")): panel(os.path.join(d, "panel030.jpg"))
    for i, n in enumerate(("lever030", "key030", "toggle030")):   # dial strips keep their rendered grain (size)
        p = os.path.join(d, n + ".png")
        if os.path.exists(p): sprite(p, 100 + i)
    print("finished", d)

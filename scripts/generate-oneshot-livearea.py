#!/usr/bin/env python3
"""Generate copyright-safe, minimalist OneShot PS Vita LiveArea 8-bit indexed PNGs.

Outputs (strictly PNG color type 3, 8-bit palette):
  - icon0.png   (128x128)
  - bg.png      (840x500)
  - startup.png (280x158)
"""
import math
import os
import struct
import sys
import zlib


# Clean 5x7 pixel-vector glyph bitmaps for crisp minimalist "OneShot" / subtitle text
GLYPHS = {
    'O': [
        "01110",
        "10001",
        "10001",
        "10001",
        "10001",
        "10001",
        "01110",
    ],
    'n': [
        "00000",
        "00000",
        "10110",
        "11001",
        "10001",
        "10001",
        "10001",
    ],
    'e': [
        "00000",
        "00000",
        "01110",
        "10001",
        "11111",
        "10000",
        "01110",
    ],
    'S': [
        "01111",
        "10000",
        "10000",
        "01110",
        "00001",
        "00001",
        "11110",
    ],
    'h': [
        "10000",
        "10000",
        "10110",
        "11001",
        "10001",
        "10001",
        "10001",
    ],
    'o': [
        "00000",
        "00000",
        "01110",
        "10001",
        "10001",
        "10001",
        "01110",
    ],
    't': [
        "00100",
        "00100",
        "01110",
        "00100",
        "00100",
        "00101",
        "00010",
    ],
    'P': [
        "11110",
        "10001",
        "10001",
        "11110",
        "10000",
        "10000",
        "10000",
    ],
    'V': [
        "10001",
        "10001",
        "10001",
        "10001",
        "10001",
        "01010",
        "00100",
    ],
    'I': [
        "01110",
        "00100",
        "00100",
        "00100",
        "00100",
        "00100",
        "01110",
    ],
    'T': [
        "11111",
        "00100",
        "00100",
        "00100",
        "00100",
        "00100",
        "00100",
    ],
    'A': [
        "01110",
        "10001",
        "10001",
        "11111",
        "10001",
        "10001",
        "10001",
    ],
    ' ': [
        "000",
        "000",
        "000",
        "000",
        "000",
        "000",
        "000",
    ],
}


def clamp(v, lo=0.0, hi=1.0):
    return lo if v < lo else (hi if v > hi else v)


def lerp(a, b, t):
    return a + (b - a) * t


def smoothstep(e0, e1, x):
    t = clamp((x - e0) / (e1 - e0))
    return t * t * (3.0 - 2.0 * t)


def draw_text_mask(buf, w, h, text, cx, cy, scale, color, glow_color=None):
    """Draw anti-aliased scaled vector-block text centered at (cx, cy)."""
    glyphs = [GLYPHS[ch] for ch in text]
    spacing = max(1, int(round(scale * 1.15)))
    total_w = sum(len(g[0]) * scale for g in glyphs) + spacing * (len(glyphs) - 1)
    total_h = 7 * scale
    x0 = int(round(cx - total_w / 2.0))
    y0 = int(round(cy - total_h / 2.0))

    # Optional subtle warm phosphor glow behind letters
    if glow_color is not None:
        rad = max(2, int(round(scale * 1.4)))
        cur_x = x0
        for g in glyphs:
            gw = len(g[0])
            for gy in range(7):
                for gx in range(gw):
                    if g[gy][gx] != '1':
                        continue
                    px0 = cur_x + gx * scale
                    py0 = y0 + gy * scale
                    pcx = px0 + scale * 0.5
                    pcy = py0 + scale * 0.5
                    for yy in range(max(0, py0 - rad), min(h, py0 + scale + rad)):
                        for xx in range(max(0, px0 - rad), min(w, px0 + scale + rad)):
                            d = math.hypot(xx - pcx, yy - pcy)
                            if d < rad + scale * 0.6:
                                a = (1.0 - d / (rad + scale * 0.6)) ** 2 * 0.16
                                idx = (yy * w + xx) * 3
                                buf[idx] = clamp(buf[idx] + glow_color[0] * a)
                                buf[idx + 1] = clamp(buf[idx + 1] + glow_color[1] * a)
                                buf[idx + 2] = clamp(buf[idx + 2] + glow_color[2] * a)
            cur_x += gw * scale + spacing

    # Crisp letter fill with slight top highlight
    cur_x = x0
    for g in glyphs:
        gw = len(g[0])
        for gy in range(7):
            for gx in range(gw):
                if g[gy][gx] != '1':
                    continue
                px0 = cur_x + gx * scale
                py0 = y0 + gy * scale
                for yy in range(max(0, py0), min(h, py0 + scale)):
                    shade = lerp(1.06, 0.90, (yy - y0) / max(1.0, float(total_h)))
                    for xx in range(max(0, px0), min(w, px0 + scale)):
                        idx = (yy * w + xx) * 3
                        buf[idx] = clamp(color[0] * shade)
                        buf[idx + 1] = clamp(color[1] * shade)
                        buf[idx + 2] = clamp(color[2] * shade)
        cur_x += gw * scale + spacing


def draw_lightbulb(buf, w, h, cx, cy, r, glow_scale=1.0):
    """Draw a glowing minimalist lightbulb / sun emblem centered at (cx, cy)."""
    # Precompute bounding box for the big radial halo
    halo_r = r * 4.4 * glow_scale
    x_min = max(0, int(cx - halo_r))
    x_max = min(w, int(cx + halo_r) + 1)
    y_min = max(0, int(cy - halo_r))
    y_max = min(h, int(cy + halo_r) + 1)

    neck_top = cy + r * 0.72
    neck_bot = cy + r * 1.18
    base_bot = cy + r * 1.56
    base_w = r * 0.42

    for y in range(y_min, y_max):
        dy = y - cy
        for x in range(x_min, x_max):
            dx = x - cx
            dist = math.hypot(dx, dy)
            idx = (y * w + x) * 3

            # Soft radial golden-amber sun/bulb aura
            if dist < halo_r:
                u = dist / halo_r
                fade = 1.0 - smoothstep(0.72, 1.0, u)
                outer = math.exp(-3.4 * u * u) * 0.42 * glow_scale * fade
                mid = math.exp(-10.5 * u * u) * 0.55 * glow_scale * fade
                # Subtle 8-ray sunbeam sheen
                angle = math.atan2(dy, dx)
                rays = (0.5 + 0.5 * math.cos(angle * 8.0)) ** 3
                ray_falloff = math.exp(-2.8 * u) * smoothstep(r * 0.65, r * 1.3, dist) * fade
                ray_add = rays * ray_falloff * 0.14 * glow_scale

                buf[idx] = clamp(buf[idx] + (1.00 * (outer + mid) + 0.98 * ray_add))
                buf[idx + 1] = clamp(buf[idx + 1] + (0.76 * outer + 0.90 * mid + 0.85 * ray_add))
                buf[idx + 2] = clamp(buf[idx + 2] + (0.24 * outer + 0.46 * mid + 0.35 * ray_add))

            # Glass bulb silhouette (circle smoothly tapered into neck)
            in_glass = False
            glass_edge = 0.0
            if y <= neck_bot:
                if dy <= r * 0.65:
                    d_bulb = dist - r
                else:
                    # Smooth neck taper from bulb circle down to base width
                    t = clamp((y - (cy + r * 0.65)) / (neck_bot - (cy + r * 0.65)))
                    half_w = lerp(r * math.sqrt(max(0.0, 1.0 - 0.65 * 0.65)), base_w, t)
                    d_bulb = abs(dx) - half_w
                if d_bulb < 1.2:
                    alpha = 1.0 - smoothstep(-1.0, 1.2, d_bulb)
                    if alpha > 0.001:
                        in_glass = True
                        # Radial core-to-rim warm glowing glass gradient
                        nr = clamp(dist / max(1.0, r))
                        cr = lerp(1.00, 0.98, nr)
                        cg = lerp(0.99, 0.82, nr * nr)
                        cb = lerp(0.84, 0.28, nr)
                        # Inner bright filament arch inside bulb
                        fil_d = abs(math.hypot(dx, dy + r * 0.06) - r * 0.36)
                        fil_core = (1.0 - smoothstep(0.0, max(1.5, r * 0.11), fil_d)) if dy < r * 0.25 else 0.0
                        # Vertical filament legs
                        leg_d = min(abs(dx - r * 0.20), abs(dx + r * 0.20))
                        if r * 0.02 <= dy <= r * 0.85 and leg_d < max(1.2, r * 0.07):
                            fil_core = max(fil_core, 0.72 * (1.0 - leg_d / max(1.2, r * 0.07)))
                        cr = clamp(cr + fil_core * 0.22)
                        cg = clamp(cg + fil_core * 0.20)
                        cb = clamp(cb + fil_core * 0.28)
                        # Soft specular highlight on upper-left glass
                        spec_d = math.hypot(dx + r * 0.34, dy + r * 0.36)
                        spec = math.exp(-(spec_d / (r * 0.26)) ** 2) * 0.38
                        cr = clamp(cr + spec)
                        cg = clamp(cg + spec)
                        cb = clamp(cb + spec * 0.9)

                        # Subtle golden rim outline
                        rim = smoothstep(r * 0.84, r * 0.98, dist) * 0.22
                        cr = clamp(cr + rim * 0.1)
                        cg = clamp(cg - rim * 0.06)
                        cb = clamp(cb - rim * 0.12)

                        buf[idx] = lerp(buf[idx], cr, alpha)
                        buf[idx + 1] = lerp(buf[idx + 1], cg, alpha)
                        buf[idx + 2] = lerp(buf[idx + 2], cb, alpha)

            # Metallic screw base below neck
            if not in_glass and neck_bot - 1.0 <= y <= base_bot + 1.5:
                t_base = clamp((y - neck_bot) / max(1.0, base_bot - neck_bot))
                half_w = base_w * lerp(1.0, 0.72, t_base * t_base)
                d_base = abs(dx) - half_w
                if d_base < 1.2 and y <= base_bot:
                    alpha = (1.0 - smoothstep(-0.8, 1.2, d_base)) * smoothstep(neck_bot - 1.0, neck_bot + 1.0, y)
                    # Horizontal screw thread shading
                    thread = 0.5 + 0.5 * math.sin(t_base * math.pi * 6.0)
                    cyl = 1.0 - 0.45 * (dx / max(1.0, half_w)) ** 2
                    shade = (0.34 + 0.16 * thread) * cyl
                    mr = shade * 0.78
                    mg = shade * 0.86
                    mb = shade * 1.04
                    buf[idx] = lerp(buf[idx], mr, alpha)
                    buf[idx + 1] = lerp(buf[idx + 1], mg, alpha)
                    buf[idx + 2] = lerp(buf[idx + 2], mb, alpha)


def render_backdrop(w, h, star_seed=42, grid=True):
    """Dark phosphor-blue gradient backdrop with subtle stars and phosphor grid."""
    buf = [0.0] * (w * h * 3)
    for y in range(h):
        ty = y / max(1.0, float(h - 1))
        # Deep phosphor-blue vertical gradient (#060d1c -> #0c1b36 -> #071226)
        r0 = lerp(0.024, 0.055, math.sin(ty * math.pi * 0.85))
        g0 = lerp(0.052, 0.118, math.sin(ty * math.pi * 0.85))
        b0 = lerp(0.110, 0.235, math.sin(ty * math.pi * 0.85))
        for x in range(w):
            tx = (x / max(1.0, float(w - 1))) - 0.5
            vig = 1.0 - 0.36 * (tx * tx * 2.2 + (ty - 0.45) ** 2 * 1.1)
            vig = clamp(vig, 0.52, 1.05)
            r = r0 * vig
            g = g0 * vig
            b = b0 * vig
            if grid:
                # Subtle phosphor scanline / micro-grid
                if y % 4 == 0:
                    r *= 0.95
                    g *= 0.96
                    b *= 0.98
            idx = (y * w + x) * 3
            buf[idx] = r
            buf[idx + 1] = g
            buf[idx + 2] = b

    # Deterministic phosphor motes / tiny stars
    s = star_seed
    num_stars = max(18, (w * h) // 3200)
    for _ in range(num_stars):
        s = (s * 1103515245 + 12345) & 0x7FFFFFFF
        sx = (s % max(1, w - 8)) + 4
        s = (s * 1103515245 + 12345) & 0x7FFFFFFF
        sy = (s % max(1, h - 8)) + 4
        s = (s * 1103515245 + 12345) & 0x7FFFFFFF
        bright = 0.22 + (s % 100) / 220.0
        warm = (s % 5) == 0
        sr, sg, sb = (1.0, 0.92, 0.65) if warm else (0.55, 0.82, 1.0)
        for dy in (-1, 0, 1):
            for dx in (-1, 0, 1):
                xx, yy = sx + dx, sy + dy
                if 0 <= xx < w and 0 <= yy < h:
                    k = bright if (dx == 0 and dy == 0) else bright * 0.28
                    idx = (yy * w + xx) * 3
                    buf[idx] = clamp(buf[idx] + sr * k)
                    buf[idx + 1] = clamp(buf[idx + 1] + sg * k)
                    buf[idx + 2] = clamp(buf[idx + 2] + sb * k)
    return buf


def median_cut_quantize(buf, w, h, max_colors=256):
    """Quantize float RGB buffer to <=256 palette entries with Bayer ordered dithering."""
    pixels = []
    n = w * h
    for i in range(0, n * 3, 3):
        r = int(clamp(buf[i]) * 255.0 + 0.5)
        g = int(clamp(buf[i + 1]) * 255.0 + 0.5)
        b = int(clamp(buf[i + 2]) * 255.0 + 0.5)
        pixels.append((r, g, b))

    # Build histogram weighted sample for fast median cut
    hist = {}
    for p in pixels:
        hist[p] = hist.get(p, 0) + 1

    if len(hist) <= max_colors:
        palette = list(hist.keys())
        while len(palette) < 16:
            palette.append((0, 0, 0))
    else:
        boxes = [list(hist.items())]
        while len(boxes) < max_colors:
            # Pick box with largest weighted color range
            best_i = -1
            best_score = -1
            best_ch = 0
            for bi, box in enumerate(boxes):
                if len(box) <= 1:
                    continue
                rmin = min(c[0][0] for c in box)
                rmax = max(c[0][0] for c in box)
                gmin = min(c[0][1] for c in box)
                gmax = max(c[0][1] for c in box)
                bmin = min(c[0][2] for c in box)
                bmax = max(c[0][2] for c in box)
                ranges = (rmax - rmin, gmax - gmin, bmax - bmin)
                ch = 0 if ranges[0] >= ranges[1] and ranges[0] >= ranges[2] else (1 if ranges[1] >= ranges[2] else 2)
                span = ranges[ch]
                if span == 0:
                    continue
                total_w = sum(c[1] for c in box)
                score = span * (total_w ** 0.35)
                if score > best_score:
                    best_score = score
                    best_i = bi
                    best_ch = ch
            if best_i < 0:
                break
            box = boxes.pop(best_i)
            box.sort(key=lambda item: item[0][best_ch])
            half = sum(item[1] for item in box) / 2.0
            acc = 0
            split = 1
            for idx_b, item in enumerate(box):
                acc += item[1]
                if acc >= half and idx_b + 1 < len(box):
                    split = idx_b + 1
                    break
            boxes.append(box[:split])
            boxes.append(box[split:])

        palette = []
        for box in boxes:
            tw = sum(c[1] for c in box)
            r = int(round(sum(c[0][0] * c[1] for c in box) / tw))
            g = int(round(sum(c[0][1] * c[1] for c in box) / tw))
            b = int(round(sum(c[0][2] * c[1] for c in box) / tw))
            palette.append((r, g, b))

    # Map each pixel to nearest palette entry (with subtle 4x4 Bayer dithering to avoid gradient banding)
    bayer = (
        (0, 8, 2, 10),
        (12, 4, 14, 6),
        (3, 11, 1, 9),
        (15, 7, 13, 5),
    )
    cache = {}

    def nearest(r, g, b):
        key = (r, g, b)
        res = cache.get(key)
        if res is not None:
            return res
        best_idx = 0
        best_d = 1 << 30
        for pi, (pr, pg, pb) in enumerate(palette):
            dr = r - pr
            dg = g - pg
            db = b - pb
            d = dr * dr * 3 + dg * dg * 4 + db * db * 2
            if d < best_d:
                best_d = d
                best_idx = pi
                if d == 0:
                    break
        cache[key] = best_idx
        return best_idx

    indices = bytearray(n)
    for y in range(h):
        brow = bayer[y & 3]
        row_off = y * w
        for x in range(w):
            i = (row_off + x) * 3
            dith = (brow[x & 3] / 16.0 - 0.5) * 3.0
            r = int(clamp((buf[i] * 255.0 + dith) / 255.0) * 255.0 + 0.5)
            g = int(clamp((buf[i + 1] * 255.0 + dith) / 255.0) * 255.0 + 0.5)
            b = int(clamp((buf[i + 2] * 255.0 + dith) / 255.0) * 255.0 + 0.5)
            indices[row_off + x] = nearest(r, g, b)

    return palette, indices


def write_png_indexed(path, w, h, palette, indices):
    """Write a strict 8-bit indexed palette PNG (color type 3, bit depth 8)."""
    def chunk(tag, data):
        crc = zlib.crc32(tag + data) & 0xFFFFFFFF
        return struct.pack('>I', len(data)) + tag + data + struct.pack('>I', crc)

    ihdr = struct.pack('>IIBBBBB', w, h, 8, 3, 0, 0, 0)
    plte = b''.join(struct.pack('BBB', r, g, b) for (r, g, b) in palette)

    raw = bytearray()
    for y in range(h):
        raw.append(0)  # Filter type 0 (None)
        raw.extend(indices[y * w:(y + 1) * w])
    idat = zlib.compress(bytes(raw), level=9)

    png = (
        b'\x89PNG\r\n\x1a\n'
        + chunk(b'IHDR', ihdr)
        + chunk(b'PLTE', plte)
        + chunk(b'IDAT', idat)
        + chunk(b'IEND', b'')
    )
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, 'wb') as f:
        f.write(png)


def make_icon0(out_path):
    w, h = 128, 128
    buf = render_backdrop(w, h, star_seed=101, grid=False)
    draw_lightbulb(buf, w, h, cx=64.0, cy=48.0, r=21.0, glow_scale=1.12)
    draw_text_mask(buf, w, h, "OneShot", cx=64.0, cy=105.0, scale=2,
                   color=(0.98, 0.96, 0.86), glow_color=(1.0, 0.82, 0.30))
    pal, idx = median_cut_quantize(buf, w, h, 256)
    write_png_indexed(out_path, w, h, pal, idx)


def make_bg(out_path):
    w, h = 840, 500
    buf = render_backdrop(w, h, star_seed=777, grid=True)
    # Soft dark phosphor horizon glow along the bottom
    for y in range(h):
        ty = y / float(h)
        if ty > 0.65:
            k = ((ty - 0.65) / 0.35) ** 2 * 0.16
            for x in range(w):
                idx = (y * w + x) * 3
                buf[idx] = clamp(buf[idx] + 0.08 * k)
                buf[idx + 1] = clamp(buf[idx + 1] + 0.24 * k)
                buf[idx + 2] = clamp(buf[idx + 2] + 0.45 * k)

    # Large central glowing sun/lightbulb positioned cleanly above the LiveArea gate
    draw_lightbulb(buf, w, h, cx=420.0, cy=165.0, r=58.0, glow_scale=1.25)
    # Minimalist title in the upper-left / center-below bulb
    draw_text_mask(buf, w, h, "OneShot", cx=420.0, cy=308.0, scale=6,
                   color=(0.99, 0.97, 0.88), glow_color=(1.0, 0.84, 0.34))
    pal, idx = median_cut_quantize(buf, w, h, 256)
    write_png_indexed(out_path, w, h, pal, idx)


def make_startup(out_path):
    w, h = 280, 158
    buf = render_backdrop(w, h, star_seed=313, grid=True)
    # Subtle golden border frame inside startup button
    for y in range(h):
        for x in range(w):
            edge = min(x, y, w - 1 - x, h - 1 - y)
            if edge in (2, 3):
                idx = (y * w + x) * 3
                buf[idx] = lerp(buf[idx], 0.95, 0.35)
                buf[idx + 1] = lerp(buf[idx + 1], 0.80, 0.35)
                buf[idx + 2] = lerp(buf[idx + 2], 0.38, 0.35)

    draw_lightbulb(buf, w, h, cx=72.0, cy=72.0, r=24.0, glow_scale=1.08)
    draw_text_mask(buf, w, h, "OneShot", cx=186.0, cy=68.0, scale=3,
                   color=(0.99, 0.97, 0.88), glow_color=(1.0, 0.84, 0.34))
    draw_text_mask(buf, w, h, "PS VITA", cx=186.0, cy=104.0, scale=2,
                   color=(0.68, 0.86, 1.00), glow_color=(0.30, 0.65, 1.00))
    pal, idx = median_cut_quantize(buf, w, h, 256)
    write_png_indexed(out_path, w, h, pal, idx)


def main():
    out_dir = sys.argv[1] if len(sys.argv) > 1 else os.path.join(
        os.path.dirname(os.path.abspath(__file__)), '..', 'launcher', 'livearea-oneshot'
    )
    out_dir = os.path.abspath(out_dir)
    make_icon0(os.path.join(out_dir, 'icon0.png'))
    make_bg(os.path.join(out_dir, 'bg.png'))
    make_startup(os.path.join(out_dir, 'startup.png'))
    print(f"Generated 8-bit indexed LiveArea PNGs in {out_dir}")


if __name__ == '__main__':
    main()

#!/usr/bin/env python3
"""brand_render.py - draws the Pedestal identity from its SVG sources with no third-party library.

    python tools/brand_render.py icons   <out-dir>     # pedestal.ico (16..256) + one PNG per size
    python tools/brand_render.py header  <out-dir>     # README banner PNG (2000x600) from assets/brand/pedestal-inciso.svg
    python tools/brand_render.py preview <out-dir>     # icon at 16/32 px real size, README banner on light and dark pages

Sources: the project's own logo, assets/brand/pedestal-symbol.svg (the emblem alone) and assets/brand/pedestal-inciso.svg
(emblem + name), or another folder named in FSR_BRAND_DIR. The repository ships none yet (the first drawing, made with
Recraft's free plan, was kept out of it: its permission to distribute was not available); with no logo in the folder the
script stops, and CMake and tools/package_pedestal.sh build as before. When the logo exists: run `icons` and `header`
into assets/brand/ (pedestal.ico there makes both build the icon in as resource 1: Explorer, title bar, taskbar).
GREEN and CREAM below are the colours of the first drawing; change them with the new logo.
The SVGs hold only filled paths (M, L, C, z), plain rectangles and affine transforms; anything else stops the script.
Output is deterministic (same bytes on every run). Run it with any Python 3.8+ (no PIL, no cairo).
"""
import math, os, re, struct, sys, zlib

HERE = os.path.dirname(os.path.abspath(__file__))
BRAND = os.environ.get('FSR_BRAND_DIR') or os.path.join(HERE, '..', 'assets', 'brand')
GREEN = (0x17, 0x28, 0x24)      # background of pedestal-inciso.svg
CREAM = (0xEC, 0xE6, 0xD7)      # fill of its drawing


# ---------------------------------------------------------------- SVG (the small subset the sources use)
def hexcolor(s):
    s = s.strip().lstrip('#')
    return tuple(int(s[i:i + 2], 16) for i in (0, 2, 4))


def parse_matrix(t):
    if not t:
        return (1, 0, 0, 1, 0, 0)
    m = re.fullmatch(r'\s*matrix\(([^)]*)\)\s*', t)
    if m:
        v = [float(x) for x in re.split(r'[ ,]+', m.group(1).strip())]
        return tuple(v)
    m = re.fullmatch(r'\s*translate\(([^)]*)\)\s*', t)
    if m:
        v = [float(x) for x in re.split(r'[ ,]+', m.group(1).strip())]
        return (1, 0, 0, 1, v[0], v[1] if len(v) > 1 else 0.0)
    raise SystemExit('brand_render: unsupported transform ' + t)


def parse_path(d):
    """-> list of subpaths, each a list of segments ('L', p1) / ('C', c1, c2, p) starting at its first point."""
    tok = re.findall(r'[MLCZz]|-?\d*\.?\d+(?:e-?\d+)?', d)
    subs, cur, i, pt = [], None, 0, (0.0, 0.0)
    cmd = None
    while i < len(tok):
        if re.fullmatch(r'[MLCZz]', tok[i]):
            cmd = tok[i]
            i += 1
            if cmd in 'Zz':
                if cur:
                    subs.append(cur)
                cur = None
                continue
        n = {'M': 2, 'L': 2, 'C': 6}.get(cmd)
        if n is None:
            raise SystemExit('brand_render: unsupported path command ' + str(cmd))
        v = [float(x) for x in tok[i:i + n]]
        i += n
        if cmd == 'M':
            if cur:
                subs.append(cur)
            pt = (v[0], v[1])
            cur = [('M', pt)]
            cmd = 'L'
        elif cmd == 'L':
            pt = (v[0], v[1])
            cur.append(('L', pt))
        else:
            cur.append(('C', (v[0], v[1]), (v[2], v[3]), (v[4], v[5])))
            pt = (v[4], v[5])
    if cur:
        subs.append(cur)
    return subs


def read_svg(path):
    s = open(path, encoding='utf-8').read()
    vb = re.search(r'viewBox="([^"]+)"', s)
    x0, y0, w, h = [float(x) for x in vb.group(1).split()]
    items = []
    for m in re.finditer(r'<(rect|path)\b([^>]*)/?>', s):
        a = dict(re.findall(r'([\w-]+)="([^"]*)"', m.group(2)))
        if m.group(1) == 'rect':
            items.append(('rect', hexcolor(a['fill'])))
        else:
            items.append(('path', hexcolor(a.get('fill', '#000000')), parse_matrix(a.get('transform')), parse_path(a['d'])))
    return w, h, items


def flatten(subs, mat, tol=0.15):
    """Polygons (lists of points) in output space; curves are split until they are within ~tol pixels of straight."""
    a, b, c, d, e, f = mat
    out = []
    for sub in subs:
        pts = []
        p0 = None
        for seg in sub:
            if seg[0] in ('M', 'L'):
                p = seg[1]
                p0 = p
                pts.append((a * p[0] + c * p[1] + e, b * p[0] + d * p[1] + f))
            else:
                q = [p0, seg[1], seg[2], seg[3]]
                q = [(a * x + c * y + e, b * x + d * y + f) for x, y in q]
                length = sum(math.dist(q[k], q[k + 1]) for k in range(3))
                n = max(2, min(64, int(math.sqrt(length / tol) * 0.9) + 1))
                for k in range(1, n + 1):
                    t = k / n
                    u = 1 - t
                    pts.append((u ** 3 * q[0][0] + 3 * u * u * t * q[1][0] + 3 * u * t * t * q[2][0] + t ** 3 * q[3][0],
                                u ** 3 * q[0][1] + 3 * u * u * t * q[1][1] + 3 * u * t * t * q[2][1] + t ** 3 * q[3][1]))
                p0 = seg[3]
        if len(pts) >= 3:
            out.append(pts)
    return out


# ---------------------------------------------------------------- scan conversion (non-zero, 4 sample rows per pixel)
SS = 4


def fill(canvas, W, H, polys, color, alpha=1.0):
    """Blends `color` into canvas (list of rows of [r,g,b,a] floats 0..255, a 0..1) where the polygons cover."""
    edges = []
    ymin, ymax = 1e9, -1e9
    for poly in polys:
        n = len(poly)
        for k in range(n):
            x0, y0 = poly[k]
            x1, y1 = poly[(k + 1) % n]
            if y0 == y1:
                continue
            d = 1 if y1 > y0 else -1
            if y0 > y1:
                x0, y0, x1, y1 = x1, y1, x0, y0
            edges.append((y0, y1, x0, (x1 - x0) / (y1 - y0), d))
            ymin, ymax = min(ymin, y0), max(ymax, y1)
    if not edges:
        return
    edges.sort()
    py0, py1 = max(0, int(math.floor(ymin))), min(H - 1, int(math.ceil(ymax)))
    for py in range(py0, py1 + 1):
        cov = [0.0] * (W + 2)
        any_cov = False
        for s in range(SS):
            sy = py + (s + 0.5) / SS
            xs = []
            for (ya, yb, xa, slope, d) in edges:
                if ya > sy:
                    break
                if yb > sy:
                    xs.append((xa + (sy - ya) * slope, d))
            if not xs:
                continue
            xs.sort()
            wind = 0
            for k in range(len(xs) - 1):
                wind += xs[k][1]
                if wind != 0:
                    xl, xr = max(xs[k][0], 0.0), min(xs[k + 1][0], float(W))
                    if xr <= xl:
                        continue
                    any_cov = True
                    il, ir = int(xl), int(xr)
                    if il == ir:
                        cov[il] += (xr - xl) / SS
                    else:
                        cov[il] += (il + 1 - xl) / SS
                        for x in range(il + 1, ir):
                            cov[x] += 1.0 / SS
                        cov[ir] += (xr - ir) / SS
        if not any_cov:
            continue
        row = canvas[py]
        for x in range(W):
            c = cov[x] * alpha
            if c > 0:
                c = min(c, 1.0)
                p = row[x]
                na = c + p[3] * (1 - c)
                for ch in range(3):
                    p[ch] = (color[ch] * c + p[ch] * p[3] * (1 - c)) / na if na else 0
                p[3] = na


def new_canvas(W, H, bg=None):
    return [[[bg[0], bg[1], bg[2], 1.0] if bg else [0, 0, 0, 0.0] for _ in range(W)] for _ in range(H)]


def draw_items(canvas, W, H, items, sx, sy, ox, oy):
    base = (sx, 0, 0, sy, ox, oy)
    for it in items:
        if it[0] == 'rect':
            fill(canvas, W, H, [[(0, 0), (W, 0), (W, H), (0, H)]], it[1])
        else:
            a, b, c, d, e, f = it[2]
            m = (base[0] * a, base[3] * b, base[0] * c, base[3] * d, base[0] * e + base[4], base[3] * f + base[5])
            fill(canvas, W, H, flatten(it[3], m), it[1])


def bbox(items):
    xs, ys = [], []
    for it in items:
        if it[0] == 'path':
            for poly in flatten(it[3], it[2], tol=1.0):
                for x, y in poly:
                    xs.append(x)
                    ys.append(y)
    return min(xs), min(ys), max(xs), max(ys)


def rounded_square(size, radius):
    k = 0.5522847498 * radius
    s = size
    r = radius
    return [[(r, 0), (s - r, 0), (s, r), (s, s - r), (s - r, s), (r, s), (0, s - r), (0, r)]], k


def tile_poly(size, r, steps=24):
    pts = []
    for cx, cy, a0 in ((size - r, r, -90), (size - r, size - r, 0), (r, size - r, 90), (r, r, 180)):
        for k in range(steps + 1):
            a = math.radians(a0 + 90.0 * k / steps)
            pts.append((cx + r * math.cos(a), cy + r * math.sin(a)))
    return [pts]


# ---------------------------------------------------------------- PNG / ICO
def png_bytes(canvas, W, H):
    raw = bytearray()
    for row in canvas:
        raw.append(0)
        for r, g, b, a in row:
            raw += bytes((int(round(r)), int(round(g)), int(round(b)), int(round(a * 255))))

    def chunk(t, data):
        c = struct.pack('>I', len(data)) + t + data
        return c + struct.pack('>I', zlib.crc32(t + data) & 0xffffffff)
    return (b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', struct.pack('>IIBBBBB', W, H, 8, 6, 0, 0, 0)) +
            chunk(b'IDAT', zlib.compress(bytes(raw), 9)) + chunk(b'IEND', b''))


def ico_bytes(images):
    """images: list of (size, png bytes); PNG-compressed entries (Windows Vista and later)."""
    out = struct.pack('<HHH', 0, 1, len(images))
    off = 6 + 16 * len(images)
    body = b''
    for size, png in images:
        out += struct.pack('<BBBBHHII', size % 256, size % 256, 0, 0, 1, 32, len(png), off + len(body))
        body += png
    return out + body


# ---------------------------------------------------------------- the identity
def symbol_canvas(size, sym):
    """The emblem on a dark rounded tile, `size` px square (the icon)."""
    w, h, items = sym
    x0, y0, x1, y1 = bbox(items)
    small = size <= 24
    fit = (0.92 if small else 0.78) * size
    s = fit / (y1 - y0)
    if (x1 - x0) * s > 0.9 * size:
        s = 0.9 * size / (x1 - x0)
    ox = (size - (x1 - x0) * s) / 2 - x0 * s
    oy = (size - (y1 - y0) * s) / 2 - y0 * s
    cv = new_canvas(size, size)
    fill(cv, size, size, tile_poly(size, size * (0.16 if small else 0.22)), GREEN)
    for it in items:
        if it[0] == 'path':
            a, b, c, d, e, f = it[2]
            m = (s * a, s * b, s * c, s * d, s * e + ox, s * f + oy)
            fill(cv, size, size, flatten(it[3], m), CREAM)
    return cv


def banner_canvas(W, H, inciso):
    w, h, items = inciso
    cv = new_canvas(W, H)
    draw_items(cv, W, H, items, W / w, H / h, 0, 0)
    return cv


def write(path, data):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    open(path, 'wb').write(data)


SIZES = (16, 24, 32, 48, 64, 128, 256)


def cmd_icons(out):
    sym = read_svg(os.path.join(BRAND, 'pedestal-symbol.svg'))
    imgs = []
    for sz in SIZES:
        png = png_bytes(symbol_canvas(sz, sym), sz, sz)
        write(os.path.join(out, 'pedestal-icon-%d.png' % sz), png)
        imgs.append((sz, png))
    write(os.path.join(out, 'pedestal.ico'), ico_bytes(imgs))
    print('icons:', ', '.join(str(s) for s in SIZES), '->', os.path.join(out, 'pedestal.ico'))


def cmd_header(out):
    inc = read_svg(os.path.join(BRAND, 'pedestal-inciso.svg'))
    write(os.path.join(out, 'pedestal-header.png'), png_bytes(banner_canvas(2000, 600, inc), 2000, 600))
    print('header ->', os.path.join(out, 'pedestal-header.png'))


def over(cv, W, H, bg):
    return [[[p[0] * p[3] + bg[0] * (1 - p[3]), p[1] * p[3] + bg[1] * (1 - p[3]), p[2] * p[3] + bg[2] * (1 - p[3]), 1.0] for p in row] for row in cv]


def cmd_preview(out):
    """Icon at real size (16, 32) on a light and a dark surface, each also enlarged x8 by repeating pixels, and the README
    banner (shown at the width GitHub gives it, 880 px) on GitHub's light (#ffffff) and dark (#0d1117) page colours."""
    sym = read_svg(os.path.join(BRAND, 'pedestal-symbol.svg'))
    inc = read_svg(os.path.join(BRAND, 'pedestal-inciso.svg'))
    pad = 16
    half = 5 * pad + 16 + 32 + 16 * 8 + 32 * 8
    sheetW, sheetH = 2 * half, 32 * 8 + 2 * pad
    sheet = new_canvas(sheetW, sheetH)
    for surf, x0 in ((0, 0), (1, half)):
        bgc = (255, 255, 255) if surf == 0 else (0x1e, 0x1e, 0x1e)
        for y in range(sheetH):
            for x in range(x0, x0 + half):
                sheet[y][x] = [bgc[0], bgc[1], bgc[2], 1.0]
        x = x0 + pad
        for sz, scale in ((16, 1), (32, 1), (16, 8), (32, 8)):
            ic = over(symbol_canvas(sz, sym), sz, sz, bgc)
            y = pad + (32 * 8 - sz * scale) // 2
            for yy in range(sz * scale):
                for xx in range(sz * scale):
                    sheet[y + yy][x + xx] = ic[yy // scale][xx // scale]
            x += sz * scale + pad
    write(os.path.join(out, 'preview-icon-16-32.png'), png_bytes(sheet, sheetW, sheetH))
    banner = banner_canvas(880, 264, inc)
    for name, bgc in (('light', (255, 255, 255)), ('dark', (0x0d, 0x11, 0x17))):
        W, H = 960, 264 + 2 * 24
        cv = new_canvas(W, H, bgc)
        for yy in range(264):
            for xx in range(880):
                p = banner[yy][xx]
                a = p[3]
                q = cv[24 + yy][40 + xx]
                for ch in range(3):
                    q[ch] = p[ch] * a + bgc[ch] * (1 - a)
        write(os.path.join(out, 'preview-header-%s.png' % name), png_bytes(cv, W, H))
    print('previews ->', out)


if __name__ == '__main__':
    if len(sys.argv) != 3 or sys.argv[1] not in ('icons', 'header', 'preview'):
        raise SystemExit(__doc__)
    {'icons': cmd_icons, 'header': cmd_header, 'preview': cmd_preview}[sys.argv[1]](sys.argv[2])

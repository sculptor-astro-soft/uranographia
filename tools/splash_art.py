#!/usr/bin/env python3
"""
Medallions for the start-up windows of the Sculptor Astro Soft desktop apps: one family, engraved in gold on night
blue, each echoing the old work its app is named after.

    uranographia    a star chart (Bode's Uranographia): Orion and its neighbours, real stars and figures
    photometria     a frame of stars with the aperture rings, and the light curve they give
    astrographia    a plate with its reticle, a moving object at three times, and its orbit behind
    heliographia    the Sun with its heliographic grid and groups of spots (the old projection drawings)
    selenographia   the Moon at first quarter, terminator and craters (Hevelius' Selenographia)
    telescopium     a refractor cut lengthwise, its rays to the focus, and the Airy disc there in relief
                    (-b: the same refractor and the star test below it, inside focus, focus, outside focus;
                     -c: a Cassegrain, with the shadow of its secondary and spider in the defocused figures;
                     -d: the star test alone, the Airy disc in relief between the star inside and outside focus;
                     -e: the same, with the two defocused figures lying on the plane of the relief;
                     -f: the star test as black-and-white photographs, inside focus, focus, outside focus;
                     -g: a wide Airy pattern in relief, in black and white, with the cone of rays behind it;
                     -h: the Airy pattern as a shaded grey surface, between the star inside and outside focus as
                         black-and-white photographs;
                     -i: a double star just resolved, its two Airy patterns as one smooth shaded surface;
                     -j: the same double as the eyepiece shows it, overexposed, in black and white)

Usage: tools/splash_art.py [DATA_SKY_DIR] [OUT_DIR]   →  OUT_DIR/<app>.svg (then rsvg-convert makes the PNGs)
"""
import csv, json, math, os, random, sys

SKY = sys.argv[1] if len(sys.argv) > 1 else os.path.join(os.path.dirname(__file__), '..', 'data', 'sky')
OUT = sys.argv[2] if len(sys.argv) > 2 else os.path.join(os.path.dirname(__file__), '..', 'art', 'splash')
S = 336                      # drawn at twice the size it is shown
C = S / 2
R = 150                      # radius of the medallion
RI = 132                     # radius of the picture inside the rings
GOLD = '#d9b054'
GOLD2 = '#a8843a'
CREAM = '#f1e6c8'
NIGHT = '#0b1220'
D = math.pi / 180


def head(extra_defs=''):
    return f'''<svg xmlns="http://www.w3.org/2000/svg" width="{S}" height="{S}" viewBox="0 0 {S} {S}">
<defs>
  <radialGradient id="sky" cx="50%" cy="45%" r="60%">
    <stop offset="0" stop-color="#16233b"/><stop offset="1" stop-color="{NIGHT}"/>
  </radialGradient>
  <clipPath id="inside"><circle cx="{C}" cy="{C}" r="{RI}"/></clipPath>
  {extra_defs}
</defs>
<circle cx="{C}" cy="{C}" r="{R}" fill="url(#sky)"/>
'''


def frame():
    """The rim shared by all: two gold rings and a scale of degrees between them, like an astrolabe."""
    out = [f'<circle cx="{C}" cy="{C}" r="{R}" fill="none" stroke="{GOLD}" stroke-width="3"/>',
           f'<circle cx="{C}" cy="{C}" r="{R - 6}" fill="none" stroke="{GOLD}" stroke-width="0.8"/>',
           f'<circle cx="{C}" cy="{C}" r="{RI + 1}" fill="none" stroke="{GOLD}" stroke-width="1.4"/>']
    for k in range(0, 360, 5):
        a = k * D
        l = 7 if k % 30 == 0 else 4 if k % 10 == 0 else 2.5
        r0 = R - 6
        out.append(f'<line x1="{C + r0 * math.cos(a):.2f}" y1="{C + r0 * math.sin(a):.2f}" '
                   f'x2="{C + (r0 - l) * math.cos(a):.2f}" y2="{C + (r0 - l) * math.sin(a):.2f}" '
                   f'stroke="{GOLD}" stroke-width="{1.1 if k % 30 == 0 else 0.7}"/>')
    # four small stars at the cardinal points of the rim
    for k in range(4):
        a = k * math.pi / 2 - math.pi / 2
        x, y = C + (R - 3) * math.cos(a), C + (R - 3) * math.sin(a)
        out.append(star_shape(x, y, 4.2, 1.6, GOLD))
    return '\n'.join(out)


def star_shape(x, y, r1, r2, col, n=4, rot=-90):
    pts = []
    for i in range(2 * n):
        a = (rot + i * 180 / n) * D
        r = r1 if i % 2 == 0 else r2
        pts.append(f'{x + r * math.cos(a):.2f},{y + r * math.sin(a):.2f}')
    return f'<polygon points="{" ".join(pts)}" fill="{col}"/>'


def save(name, body, extra_defs=''):
    os.makedirs(OUT, exist_ok=True)
    with open(os.path.join(OUT, name + '.svg'), 'w') as f:
        f.write(head(extra_defs) + f'<g clip-path="url(#inside)">\n{body}\n</g>\n' + frame() + '\n</svg>\n')


# ---------------------------------------------------------------- uranographia

def stereo(ra, dec, ra0, dec0, scale):
    ra, dec, ra0, dec0 = ra * D, dec * D, ra0 * D, dec0 * D
    c = math.sin(dec0) * math.sin(dec) + math.cos(dec0) * math.cos(dec) * math.cos(ra - ra0)
    k = 2 / (1 + c)
    x = -k * math.cos(dec) * math.sin(ra - ra0)
    y = -k * (math.cos(dec0) * math.sin(dec) - math.sin(dec0) * math.cos(dec) * math.cos(ra - ra0))
    return C + scale * x, C + scale * y, c


def uranographia():
    ra0, dec0, sc = 86.0, 4.0, 255
    out = []
    # graticule: hours and ten-degree parallels
    for h in range(0, 24):
        pts = [stereo(h * 15, d, ra0, dec0, sc) for d in range(-80, 81, 2)]
        out.append(polyline([(x, y) for x, y, c in pts if c > -0.2], GOLD2, 0.6, opacity=0.55))
    for dec in range(-80, 81, 10):
        pts = [stereo(r, dec, ra0, dec0, sc) for r in range(0, 361, 2)]
        out.append(polyline([(x, y) for x, y, c in pts if c > -0.2], GOLD2, 1.0 if dec == 0 else 0.6, opacity=0.55))
    # the ecliptic, dashed
    eps = 23.44 * D
    pts = []
    for l in range(0, 361, 2):
        lam = l * D
        ra = math.atan2(math.sin(lam) * math.cos(eps), math.cos(lam)) / D % 360
        dec = math.asin(math.sin(eps) * math.sin(lam)) / D
        x, y, c = stereo(ra, dec, ra0, dec0, sc)
        if c > 0: pts.append((x, y))
    out.append(polyline(pts, GOLD, 1.0, dash='5 4', opacity=0.8))
    # constellation figures of the region
    lines = json.load(open(os.path.join(SKY, 'lines.json')))
    for f in lines['features']:
        if f['id'] not in ('Ori', 'Tau', 'Gem', 'Mon', 'CMa', 'CMi', 'Lep', 'Eri', 'Aur'):
            continue
        for seg in f['coordinates']:
            p = [stereo(ra % 360, dec, ra0, dec0, sc) for ra, dec in seg]
            out.append(polyline([(x, y) for x, y, c in p if c > 0], GOLD, 1.1, opacity=0.9))
    # stars, sized by magnitude, a dark ring to sit on the lines
    with open(os.path.join(SKY, 'stars.csv')) as fh:
        rd = csv.DictReader(fh)
        stars = [(float(r['ra']), float(r['dec']), float(r['mag'])) for r in rd]
    for ra, dec, m in sorted(stars, key=lambda s: -s[2]):
        if m > 5.6:
            continue
        x, y, c = stereo(ra, dec, ra0, dec0, sc)
        if c < 0.3 or math.hypot(x - C, y - C) > RI + 4:
            continue
        r = max(0.7, 4.6 - 0.75 * (m + 1))
        out.append(f'<circle cx="{x:.2f}" cy="{y:.2f}" r="{r + 0.9:.2f}" fill="{NIGHT}"/>')
        out.append(f'<circle cx="{x:.2f}" cy="{y:.2f}" r="{r:.2f}" fill="{CREAM}"/>')
    # the names, in spaced capitals as on the old plates
    for name, ra, dec in (('ORION', 80.5, 13.0), ('TAURUS', 66.0, 22.0), ('GEMINI', 100.0, 27.0), ('MONOCEROS', 101.0, -3.5),
                          ('LEPUS', 84.0, -21.5), ('ERIDANUS', 69.0, -11.0)):
        x, y, c = stereo(ra, dec, ra0, dec0, sc)
        hw = len(name) * 4.6 + 4   # half its width, spacing included
        for _ in range(40):   # pulled toward the centre until both ends are inside
            if math.hypot(x - hw - C, y - C) < RI - 8 and math.hypot(x + hw - C, y - C) < RI - 8: break
            x += (C - x) * 0.06; y += (C - y) * 0.06
        if c > 0.3:
            out.append(f'<text x="{x:.1f}" y="{y:.1f}" fill="{GOLD}" fill-opacity="0.85" font-family="serif" font-size="9.5" '
                       f'letter-spacing="2.2" text-anchor="middle">{name}</text>')
    # the Orion Nebula, engraved as a little cloud
    x, y, _ = stereo(83.82, -5.39, ra0, dec0, sc)
    out.append(f'<ellipse cx="{x:.1f}" cy="{y:.1f}" rx="5" ry="3.6" fill="none" stroke="{GOLD}" stroke-width="0.8" '
               f'stroke-dasharray="1.4 1.2" transform="rotate(-30 {x:.1f} {y:.1f})"/>')
    save('uranographia', '\n'.join(out))


def polyline(pts, col, w, dash=None, opacity=1.0):
    if len(pts) < 2:
        return ''
    d = ' '.join(f'{x:.2f},{y:.2f}' for x, y in pts)
    extra = f' stroke-dasharray="{dash}"' if dash else ''
    return f'<polyline points="{d}" fill="none" stroke="{col}" stroke-width="{w}" stroke-opacity="{opacity}" ' \
           f'stroke-linecap="round" stroke-linejoin="round"{extra}/>'


# ---------------------------------------------------------------- photometria

def soft_star(x, y, r):
    return f'<circle cx="{x:.2f}" cy="{y:.2f}" r="{r * 2.2:.2f}" fill="url(#psf)"/>' \
           f'<circle cx="{x:.2f}" cy="{y:.2f}" r="{r * 0.55:.2f}" fill="{CREAM}"/>'


def photometria():
    rnd = random.Random(7)
    defs = f'''<radialGradient id="psf"><stop offset="0" stop-color="{CREAM}" stop-opacity="0.95"/>
      <stop offset="0.35" stop-color="{CREAM}" stop-opacity="0.45"/><stop offset="1" stop-color="{CREAM}" stop-opacity="0"/></radialGradient>'''
    out = []
    # the frame of the sensor, with its pixel grid barely there
    x0, y0, w, h = C - 92, C - 104, 184, 124
    out.append(f'<rect x="{x0}" y="{y0}" width="{w}" height="{h}" fill="#05080f" stroke="{GOLD}" stroke-width="1.2"/>')
    for i in range(1, 23):
        out.append(f'<line x1="{x0 + i * w / 23:.1f}" y1="{y0}" x2="{x0 + i * w / 23:.1f}" y2="{y0 + h}" stroke="{GOLD2}" stroke-width="0.3" stroke-opacity="0.35"/>')
    for i in range(1, 16):
        out.append(f'<line x1="{x0}" y1="{y0 + i * h / 16:.1f}" x2="{x0 + w}" y2="{y0 + i * h / 16:.1f}" stroke="{GOLD2}" stroke-width="0.3" stroke-opacity="0.35"/>')
    for _ in range(46):
        sx, sy = x0 + rnd.uniform(6, w - 6), y0 + rnd.uniform(6, h - 6)
        out.append(soft_star(sx, sy, rnd.choice([0.8, 1.0, 1.2, 1.5, 2.0, 2.6])))
    # the variable, its comparison and their apertures
    for (sx, sy, r, lab) in ((C - 22, C - 48, 3.6, 'V'), (C + 48, C - 70, 3.0, 'C')):
        out.append(soft_star(sx, sy, r))
        out.append(f'<circle cx="{sx}" cy="{sy}" r="9" fill="none" stroke="{GOLD}" stroke-width="1.2"/>')
        out.append(f'<circle cx="{sx}" cy="{sy}" r="14" fill="none" stroke="{GOLD}" stroke-width="0.7" stroke-dasharray="2 2"/>')
        out.append(f'<circle cx="{sx}" cy="{sy}" r="19" fill="none" stroke="{GOLD}" stroke-width="0.7" stroke-dasharray="2 2"/>')
        out.append(f'<text x="{sx + 15}" y="{sy - 14}" fill="{GOLD}" font-family="serif" font-style="italic" font-size="11">{lab}</text>')
    # the light curve below: an eclipse
    gx0, gy0, gw, gh = C - 92, C + 34, 184, 66
    out.append(f'<line x1="{gx0}" y1="{gy0 + gh}" x2="{gx0 + gw}" y2="{gy0 + gh}" stroke="{GOLD}" stroke-width="1"/>')
    out.append(f'<line x1="{gx0}" y1="{gy0}" x2="{gx0}" y2="{gy0 + gh}" stroke="{GOLD}" stroke-width="1"/>')
    for i in range(1, 9):
        tx = gx0 + i * gw / 9
        out.append(f'<line x1="{tx:.1f}" y1="{gy0 + gh}" x2="{tx:.1f}" y2="{gy0 + gh - 3}" stroke="{GOLD}" stroke-width="0.8"/>')
    pts = []
    for i in range(70):
        t = i / 69
        depth = 0.75 * math.exp(-((t - 0.5) / 0.11) ** 2) + 0.18 * math.exp(-((t - 0.04) / 0.07) ** 2) + 0.18 * math.exp(-((t - 0.96) / 0.07) ** 2)
        y = gy0 + 10 + depth * (gh - 18) + rnd.gauss(0, 1.1)
        x = gx0 + 6 + t * (gw - 12)
        pts.append((x, y))
        out.append(f'<circle cx="{x:.2f}" cy="{y:.2f}" r="1.25" fill="{CREAM}"/>')
    model = []
    for i in range(120):
        t = i / 119
        depth = 0.75 * math.exp(-((t - 0.5) / 0.11) ** 2) + 0.18 * math.exp(-((t - 0.04) / 0.07) ** 2) + 0.18 * math.exp(-((t - 0.96) / 0.07) ** 2)
        model.append((gx0 + 6 + t * (gw - 12), gy0 + 10 + depth * (gh - 18)))
    out.append(polyline(model, GOLD, 1.0, opacity=0.8))
    save('photometria', '\n'.join(out), defs)


# ---------------------------------------------------------------- astrographia

def astrographia():
    rnd = random.Random(11)
    out = []
    # behind: the Sun, the Earth's orbit and the object's ellipse
    sx, sy = C + 34, C + 40
    out.append(f'<circle cx="{sx}" cy="{sy}" r="62" fill="none" stroke="{GOLD}" stroke-width="1" stroke-opacity="0.85"/>')
    a, e, w = 112, 0.48, -28
    c = a * e
    b = a * math.sqrt(1 - e * e)
    out.append(f'<ellipse cx="{sx - c * math.cos(w * D):.1f}" cy="{sy - c * math.sin(w * D):.1f}" rx="{a}" ry="{b:.1f}" '
               f'transform="rotate({w} {sx - c * math.cos(w * D):.1f} {sy - c * math.sin(w * D):.1f})" fill="none" '
               f'stroke="{GOLD}" stroke-width="1.3" stroke-dasharray="5 3"/>')
    for k in range(12):   # rays of the Sun
        aa = k * 30 * D
        out.append(f'<line x1="{sx + 6 * math.cos(aa):.1f}" y1="{sy + 6 * math.sin(aa):.1f}" x2="{sx + 10 * math.cos(aa):.1f}" '
                   f'y2="{sy + 10 * math.sin(aa):.1f}" stroke="{GOLD}" stroke-width="0.9"/>')
    out.append(f'<circle cx="{sx}" cy="{sy}" r="4.5" fill="{GOLD}"/>')
    ex, ey = sx + 62 * math.cos(200 * D), sy + 62 * math.sin(200 * D)
    out.append(f'<circle cx="{ex:.1f}" cy="{ey:.1f}" r="3" fill="none" stroke="{CREAM}" stroke-width="1"/>')
    out.append(f'<line x1="{ex - 3:.1f}" y1="{ey:.1f}" x2="{ex + 3:.1f}" y2="{ey:.1f}" stroke="{CREAM}" stroke-width="0.8"/>')
    out.append(f'<line x1="{ex:.1f}" y1="{ey - 3:.1f}" x2="{ex:.1f}" y2="{ey + 3:.1f}" stroke="{CREAM}" stroke-width="0.8"/>')
    # in front: the plate, tilted, with its stars and reticle
    px, py, pw = C - 38, C - 36, 132
    g = [f'<g transform="rotate(-8 {px} {py})">',
         f'<rect x="{px - pw / 2}" y="{py - pw / 2}" width="{pw}" height="{pw}" fill="#05080f" fill-opacity="0.92" stroke="{GOLD}" stroke-width="1.3"/>']
    for i in range(1, 8):
        t = px - pw / 2 + i * pw / 8
        g.append(f'<line x1="{t:.1f}" y1="{py - pw / 2}" x2="{t:.1f}" y2="{py + pw / 2}" stroke="{GOLD2}" stroke-width="0.35" stroke-opacity="0.5"/>')
        t = py - pw / 2 + i * pw / 8
        g.append(f'<line x1="{px - pw / 2}" y1="{t:.1f}" x2="{px + pw / 2}" y2="{t:.1f}" stroke="{GOLD2}" stroke-width="0.35" stroke-opacity="0.5"/>')
    for _ in range(40):
        x, y = px + rnd.uniform(-pw / 2 + 4, pw / 2 - 4), py + rnd.uniform(-pw / 2 + 4, pw / 2 - 4)
        g.append(f'<circle cx="{x:.1f}" cy="{y:.1f}" r="{rnd.choice([0.8, 1.0, 1.3, 1.7, 2.3]):.1f}" fill="{CREAM}"/>')
    # the moving object at three times
    for i in range(3):
        x, y = px - 34 + i * 27, py + 26 - i * 17
        g.append(f'<circle cx="{x}" cy="{y}" r="1.8" fill="{CREAM}"/>')
        g.append(f'<circle cx="{x}" cy="{y}" r="6" fill="none" stroke="{GOLD}" stroke-width="1.1"/>')
        g.append(f'<text x="{x + 6}" y="{y + 13}" fill="{GOLD}" font-family="serif" font-style="italic" font-size="9">t{i + 1}</text>')
    g.append(f'<line x1="{px - 34}" y1="{py + 26}" x2="{px + 20 + 14}" y2="{py - 8 - 9}" stroke="{GOLD}" stroke-width="0.8" stroke-dasharray="2.5 2"/>')
    # reticle with its scale
    g.append(f'<line x1="{px - pw / 2}" y1="{py}" x2="{px + pw / 2}" y2="{py}" stroke="{GOLD}" stroke-width="0.7"/>')
    g.append(f'<line x1="{px}" y1="{py - pw / 2}" x2="{px}" y2="{py + pw / 2}" stroke="{GOLD}" stroke-width="0.7"/>')
    for i in range(-6, 7):
        if i == 0: continue
        l = 4 if i % 2 == 0 else 2
        g.append(f'<line x1="{px + i * 9}" y1="{py - l}" x2="{px + i * 9}" y2="{py + l}" stroke="{GOLD}" stroke-width="0.7"/>')
        g.append(f'<line x1="{px - l}" y1="{py + i * 9}" x2="{px + l}" y2="{py + i * 9}" stroke="{GOLD}" stroke-width="0.7"/>')
    g.append('</g>')
    out += g
    save('astrographia', '\n'.join(out))


# ---------------------------------------------------------------- heliographia

def heliographia():
    rnd = random.Random(3)
    rs = 112
    defs = f'''<radialGradient id="limb" cx="50%" cy="50%" r="50%">
      <stop offset="0" stop-color="#f6e7b8"/><stop offset="0.7" stop-color="#e9c97a"/><stop offset="1" stop-color="#b98a3a"/></radialGradient>'''
    out = [f'<circle cx="{C}" cy="{C}" r="{rs}" fill="url(#limb)"/>']
    B0, P = 5 * D, -12 * D   # tilt of the axis toward us, and its position angle

    def helio(lat, lon):
        """Heliographic latitude, longitude from the central meridian → disc (x, y), visible."""
        lat, lon = lat * D, lon * D
        x = math.cos(lat) * math.sin(lon)
        y = math.sin(lat) * math.cos(B0) - math.cos(lat) * math.cos(lon) * math.sin(B0)
        z = math.sin(lat) * math.sin(B0) + math.cos(lat) * math.cos(lon) * math.cos(B0)
        xr = x * math.cos(P) - y * math.sin(P)
        yr = x * math.sin(P) + y * math.cos(P)
        return C + rs * xr, C - rs * yr, z
    for lon in range(-90, 91, 15):
        pts = [helio(lat, lon) for lat in range(-90, 91, 3)]
        out.append(polyline([(x, y) for x, y, z in pts if z > 0], '#7a5420', 0.6, opacity=0.6))
    for lat in range(-75, 76, 15):
        pts = [helio(lat, lon) for lon in range(-90, 91, 3)]
        out.append(polyline([(x, y) for x, y, z in pts if z > 0], '#7a5420', 1.0 if lat == 0 else 0.6, opacity=0.6))
    # groups of spots in the royal zones: penumbra, umbra, and their pores

    def spot(lat, lon, r):
        x, y, z = helio(lat, lon)
        if z < 0.15: return ''
        fx = max(0.25, z)   # foreshortened toward the limb
        ang = math.atan2(y - C, x - C) / D
        s = f'<ellipse cx="{x:.1f}" cy="{y:.1f}" rx="{r * fx:.2f}" ry="{r:.2f}" transform="rotate({ang:.1f} {x:.1f} {y:.1f})" fill="#8a6a3a"/>'
        s += f'<ellipse cx="{x:.1f}" cy="{y:.1f}" rx="{r * 0.5 * fx:.2f}" ry="{r * 0.5:.2f}" transform="rotate({ang:.1f} {x:.1f} {y:.1f})" fill="#2a1a0c"/>'
        return s
    for (lat, lon, n) in ((16, -38, 7), (-12, 10, 9), (22, 42, 4), (-20, -62, 3)):
        out.append(spot(lat, lon, 6.5))
        out.append(spot(lat - 1.5, lon + 9, 4.2))
        for _ in range(n):
            x, y, z = helio(lat + rnd.uniform(-3, 3), lon + rnd.uniform(-2, 8))
            if z > 0.15:
                out.append(f'<circle cx="{x:.1f}" cy="{y:.1f}" r="{rnd.uniform(0.7, 1.3):.2f}" fill="#3a2610"/>')
    out.append(f'<circle cx="{C}" cy="{C}" r="{rs}" fill="none" stroke="{GOLD}" stroke-width="1.6"/>')
    # rays around the disc, between it and the rings
    for k in range(48):
        a = k * 7.5 * D
        l = 9 if k % 2 == 0 else 5
        out.append(f'<line x1="{C + (rs + 4) * math.cos(a):.1f}" y1="{C + (rs + 4) * math.sin(a):.1f}" '
                   f'x2="{C + (rs + 4 + l) * math.cos(a):.1f}" y2="{C + (rs + 4 + l) * math.sin(a):.1f}" stroke="{GOLD}" stroke-width="1"/>')
    # N and the axis
    nx, ny, _ = helio(90, 0)
    out.append(f'<text x="{nx - 4:.1f}" y="{ny - 6:.1f}" fill="#5a3a14" font-family="serif" font-size="11" font-weight="bold">N</text>')
    save('heliographia', '\n'.join(out), defs)


# ---------------------------------------------------------------- selenographia

def selenographia():
    rnd = random.Random(5)
    rm = 112
    defs = f'''<clipPath id="lit"><path d="{lit_path(rm)}"/></clipPath>
      <radialGradient id="moon" cx="45%" cy="45%" r="60%"><stop offset="0" stop-color="#f4ead0"/><stop offset="1" stop-color="#d8c79c"/></radialGradient>'''
    out = [f'<circle cx="{C}" cy="{C}" r="{rm}" fill="#1a2438"/>']   # the night side, in earthshine
    out.append(f'<path d="{lit_path(rm)}" fill="url(#moon)"/>')
    lit = []
    # maria, as engraved darker patches (first quarter: the eastern half, north up)
    # Serenitatis, Tranquillitatis, Crisium, Fecunditatis, Nectaris, Frigoris (east half, north up)
    maria = [(0.26, -0.40, 0.17, 0.16), (0.42, -0.06, 0.20, 0.15), (0.75, -0.30, 0.10, 0.12), (0.63, 0.16, 0.11, 0.18),
             (0.38, 0.32, 0.09, 0.09), (0.18, -0.74, 0.26, 0.05)]
    for (mx, my, ax, ay) in maria:
        cx, cy = C + mx * rm, C + my * rm
        pts = []
        for k in range(24):
            a = k * 15 * D
            f = 1 + 0.08 * math.sin(3 * a + mx * 9) + 0.05 * math.cos(5 * a + my * 7)
            pts.append((cx + ax * rm * f * math.cos(a), cy + ay * rm * f * math.sin(a)))
        d = 'M' + ' L'.join(f'{x:.1f},{y:.1f}' for x, y in pts) + ' Z'
        lit.append(f'<path d="{d}" fill="#a89569" fill-opacity="0.5"/>')
    # craters: rims lit toward the Sun (east), shadow toward the terminator, thicker near it
    for _ in range(70):
        a, rr = rnd.uniform(-math.pi / 2, math.pi / 2), math.sqrt(rnd.uniform(0, 1)) * 0.95
        x, y = C + rr * rm * math.cos(a), C + rr * rm * math.sin(a)
        if x < C - 2: continue
        r = rnd.choice([1.5, 2, 2.5, 3, 4, 5.5])
        near = max(0, 1 - (x - C) / (0.45 * rm))
        lit.append(f'<circle cx="{x:.1f}" cy="{y:.1f}" r="{r}" fill="none" stroke="#8a7650" stroke-width="{0.5 + 0.5 * near:.2f}"/>')
        lit.append(f'<path d="M{x:.1f},{y - r:.1f} A{r},{r} 0 0 0 {x:.1f},{y + r:.1f} A{r * 0.55:.1f},{r} 0 0 1 {x:.1f},{y - r:.1f} Z" '
                   f'fill="#5a4a30" fill-opacity="{0.35 + 0.5 * near:.2f}"/>')
    # a bright ray crater in the south (Tycho), and stippling over the lit side
    tx, ty = C + 0.12 * rm, C + 0.70 * rm
    for k in range(9):
        a = (k * 40 + 10) * D
        lit.append(f'<line x1="{tx:.1f}" y1="{ty:.1f}" x2="{tx + 34 * math.cos(a):.1f}" y2="{ty + 34 * math.sin(a):.1f}" stroke="#fff8e6" stroke-width="1.2" stroke-opacity="0.55"/>')
    lit.append(f'<circle cx="{tx:.1f}" cy="{ty:.1f}" r="4" fill="#fff8e6" stroke="#8a7650" stroke-width="0.8"/>')
    for _ in range(900):
        a, rr = rnd.uniform(-math.pi / 2, math.pi / 2), math.sqrt(rnd.uniform(0, 1))
        x, y = C + rr * rm * math.cos(a), C + rr * rm * math.sin(a)
        lit.append(f'<circle cx="{x:.1f}" cy="{y:.1f}" r="0.45" fill="#7a6a48" fill-opacity="0.45"/>')
    out.append('<g clip-path="url(#lit)">' + '\n'.join(lit) + '</g>')
    out.append(f'<circle cx="{C}" cy="{C}" r="{rm}" fill="none" stroke="{GOLD}" stroke-width="1.6"/>')
    # a few stars in the sky around it
    for _ in range(30):
        a, rr = rnd.uniform(0, 2 * math.pi), rnd.uniform(rm + 6, RI - 2)
        out.append(f'<circle cx="{C + rr * math.cos(a):.1f}" cy="{C + rr * math.sin(a):.1f}" r="{rnd.choice([0.6, 0.8, 1.1]):.1f}" fill="{CREAM}"/>')
    save('selenographia', '\n'.join(out), defs)


def lit_path(rm):
    """First quarter, a little past: the eastern half and a sliver of the western, bounded by the terminator."""
    k = 0.18   # how far the terminator bulges west, as a fraction of the radius
    return (f'M{C:.1f},{C - rm:.1f} A{rm},{rm} 0 0 1 {C:.1f},{C + rm:.1f} '
            f'A{k * rm:.1f},{rm} 0 0 1 {C:.1f},{C - rm:.1f} Z')



# ---------------------------------------------------------------- photometria, other designs

def photometria_b():
    """The radial profile of a star: pixel values by radius, the fitted curve, aperture and sky ring."""
    rnd = random.Random(21)
    defs = f'''<radialGradient id="psf"><stop offset="0" stop-color="{CREAM}" stop-opacity="0.95"/>
      <stop offset="0.35" stop-color="{CREAM}" stop-opacity="0.45"/><stop offset="1" stop-color="{CREAM}" stop-opacity="0"/></radialGradient>'''
    out = []
    gx0, gy0, gw, gh = C - 92, C - 60, 190, 146
    ra, s1, s2 = 0.30, 0.48, 0.70   # aperture and sky ring, as fractions of the axis
    out.append(f'<rect x="{gx0 + s1 * gw:.1f}" y="{gy0}" width="{(s2 - s1) * gw:.1f}" height="{gh}" fill="{GOLD}" fill-opacity="0.10"/>')
    for f, dash in ((ra, None), (s1, '3 2'), (s2, '3 2')):
        x = gx0 + f * gw
        out.append(f'<line x1="{x:.1f}" y1="{gy0 - 4}" x2="{x:.1f}" y2="{gy0 + gh}" stroke="{GOLD}" stroke-width="{1.2 if dash is None else 0.8}"'
                   + (f' stroke-dasharray="{dash}"' if dash else '') + '/>')
    out.append(f'<text x="{gx0 + ra * gw + 3:.1f}" y="{gy0 + 6}" fill="{GOLD}" font-family="serif" font-style="italic" font-size="11">r</text>')
    out.append(f'<text x="{gx0 + (s1 + s2) / 2 * gw:.1f}" y="{gy0 + 6}" fill="{GOLD}" font-family="serif" font-style="italic" font-size="10" text-anchor="middle">cielo</text>')
    # the pixels: thin bars, a Gaussian over a noisy sky
    sky = 0.10
    for i in range(96):
        t = i / 95
        v = sky + 0.86 * math.exp(-(t / 0.13) ** 2 / 2) + rnd.gauss(0, 0.018 + 0.03 * math.exp(-(t / 0.13) ** 2 / 2))
        x = gx0 + t * gw
        h = max(0.0, v) * (gh - 8)
        out.append(f'<rect x="{x - 0.7:.1f}" y="{gy0 + gh - h:.1f}" width="1.4" height="{h:.1f}" fill="{CREAM}" fill-opacity="0.8"/>')
    curve = [(gx0 + t / 119 * gw, gy0 + gh - (sky + 0.86 * math.exp(-((t / 119) / 0.13) ** 2 / 2)) * (gh - 8)) for t in range(120)]
    out.append(polyline(curve, GOLD, 1.6))
    out.append(f'<line x1="{gx0}" y1="{gy0 + gh}" x2="{gx0 + gw}" y2="{gy0 + gh}" stroke="{GOLD}" stroke-width="1"/>')
    out.append(f'<line x1="{gx0}" y1="{gy0 - 8}" x2="{gx0}" y2="{gy0 + gh}" stroke="{GOLD}" stroke-width="1"/>')
    for i in range(1, 10):
        x = gx0 + i * gw / 10
        out.append(f'<line x1="{x:.1f}" y1="{gy0 + gh}" x2="{x:.1f}" y2="{gy0 + gh + 3}" stroke="{GOLD}" stroke-width="0.8"/>')
    # the star itself, with its rings, up in the corner
    sx, sy = C + 66, C - 44
    out.append(f'<circle cx="{sx}" cy="{sy}" r="30" fill="#05080f" stroke="{GOLD}" stroke-width="0.8"/>')
    out.append(f'<circle cx="{sx}" cy="{sy}" r="11" fill="url(#psf)"/><circle cx="{sx}" cy="{sy}" r="2.4" fill="{CREAM}"/>')
    for r, d in ((8, None), (14, '2 2'), (21, '2 2')):
        out.append(f'<circle cx="{sx}" cy="{sy}" r="{r}" fill="none" stroke="{GOLD}" stroke-width="{1.0 if d is None else 0.6}"' + (f' stroke-dasharray="{d}"' if d else '') + '/>')
    save('photometria-b', '\n'.join(out), defs)


def photometria_c():
    """The calibration: dark, flat and light, one over the other, and the star measured on the last."""
    rnd = random.Random(31)
    defs = f'''<radialGradient id="psf"><stop offset="0" stop-color="{CREAM}" stop-opacity="0.95"/>
      <stop offset="0.35" stop-color="{CREAM}" stop-opacity="0.45"/><stop offset="1" stop-color="{CREAM}" stop-opacity="0"/></radialGradient>
      <radialGradient id="flat" cx="45%" cy="45%" r="70%"><stop offset="0" stop-color="#6b6250"/><stop offset="1" stop-color="#1c1a16"/></radialGradient>'''
    out = []
    w, h = 132, 96
    frames = (('dark', C - 88, C - 84), ('flat', C - 66, C - 52), ('light', C - 44, C - 20))
    for name, x, y in frames:
        g = [f'<g transform="rotate(-6 {x + w / 2} {y + h / 2})">']
        if name == 'dark':
            g.append(f'<rect x="{x}" y="{y}" width="{w}" height="{h}" fill="#05070c" stroke="{GOLD}" stroke-width="1.1"/>')
            for _ in range(22):
                g.append(f'<rect x="{x + rnd.uniform(3, w - 4):.1f}" y="{y + rnd.uniform(3, h - 4):.1f}" width="1.2" height="1.2" fill="{CREAM}" fill-opacity="{rnd.uniform(0.3, 0.9):.2f}"/>')
        elif name == 'flat':
            g.append(f'<rect x="{x}" y="{y}" width="{w}" height="{h}" fill="url(#flat)" stroke="{GOLD}" stroke-width="1.1"/>')
            for _ in range(3):   # dust donuts
                cx, cy, r = x + rnd.uniform(20, w - 20), y + rnd.uniform(15, h - 15), rnd.uniform(5, 9)
                g.append(f'<circle cx="{cx:.1f}" cy="{cy:.1f}" r="{r:.1f}" fill="none" stroke="#2a251c" stroke-width="2.2" stroke-opacity="0.8"/>')
        else:
            g.append(f'<rect x="{x}" y="{y}" width="{w}" height="{h}" fill="#05080f" stroke="{GOLD}" stroke-width="1.3"/>')
            for _ in range(30):
                sx, sy, r = x + rnd.uniform(5, w - 5), y + rnd.uniform(5, h - 5), rnd.choice([0.8, 1.0, 1.3, 1.8, 2.4])
                g.append(f'<circle cx="{sx:.1f}" cy="{sy:.1f}" r="{r * 2.2:.1f}" fill="url(#psf)"/><circle cx="{sx:.1f}" cy="{sy:.1f}" r="{r * 0.55:.1f}" fill="{CREAM}"/>')
            sx, sy = x + w * 0.62, y + h * 0.45
            g.append(f'<circle cx="{sx:.1f}" cy="{sy:.1f}" r="7" fill="url(#psf)"/><circle cx="{sx:.1f}" cy="{sy:.1f}" r="1.8" fill="{CREAM}"/>')
            for r, d in ((6, None), (10, '2 2'), (14, '2 2')):
                g.append(f'<circle cx="{sx:.1f}" cy="{sy:.1f}" r="{r}" fill="none" stroke="{GOLD}" stroke-width="{1.0 if d is None else 0.6}"' + (f' stroke-dasharray="{d}"' if d else '') + '/>')
        g.append(f'<text x="{x + 5}" y="{y + 12}" fill="{GOLD}" font-family="serif" font-style="italic" font-size="10">{name}</text>')
        g.append('</g>')
        out += g
    save('photometria-c', '\n'.join(out), defs)


# ---------------------------------------------------------------- astrographia, other designs

def astrographia_b():
    """A plate of the Carte du Ciel: the réseau ruled on it, and the stars as three exposures, as the astrographs took them."""
    rnd = random.Random(41)
    out = []
    pw = 176
    x0, y0 = C - pw / 2, C - pw / 2 + 2
    out.append(f'<rect x="{x0}" y="{y0}" width="{pw}" height="{pw}" fill="#0a0e17" stroke="{GOLD}" stroke-width="1.4"/>')
    n = 13
    for i in range(1, n):
        t = i * pw / n
        out.append(f'<line x1="{x0 + t:.1f}" y1="{y0}" x2="{x0 + t:.1f}" y2="{y0 + pw}" stroke="{GOLD2}" stroke-width="0.45" stroke-opacity="0.7"/>')
        out.append(f'<line x1="{x0}" y1="{y0 + t:.1f}" x2="{x0 + pw}" y2="{y0 + t:.1f}" stroke="{GOLD2}" stroke-width="0.45" stroke-opacity="0.7"/>')
    for i in range(0, n + 1, 2):   # numbers of the réseau along the edges
        t = i * pw / n
        out.append(f'<text x="{x0 + t:.1f}" y="{y0 - 3}" fill="{GOLD}" font-family="serif" font-size="6.5" text-anchor="middle">{i}</text>')
    for _ in range(70):
        x, y = x0 + rnd.uniform(6, pw - 6), y0 + rnd.uniform(6, pw - 6)
        r = rnd.choice([0.7, 0.8, 1.0, 1.2, 1.6, 2.1])
        for dx, dy in ((0, 0), (2.6, 0), (1.3, 2.25)):   # the triple exposure, a little triangle
            out.append(f'<circle cx="{x + dx:.1f}" cy="{y + dy:.1f}" r="{r * 0.7:.2f}" fill="{CREAM}"/>')
    # one star under the measuring cross
    mx, my = x0 + pw * 0.62, y0 + pw * 0.38
    out.append(f'<circle cx="{mx:.1f}" cy="{my:.1f}" r="9" fill="none" stroke="{GOLD}" stroke-width="1.1"/>')
    out.append(f'<line x1="{mx - 16:.1f}" y1="{my:.1f}" x2="{mx + 16:.1f}" y2="{my:.1f}" stroke="{GOLD}" stroke-width="0.8"/>')
    out.append(f'<line x1="{mx:.1f}" y1="{my - 16:.1f}" x2="{mx:.1f}" y2="{my + 16:.1f}" stroke="{GOLD}" stroke-width="0.8"/>')
    out.append(f'<text x="{C}" y="{y0 + pw + 15}" fill="{GOLD}" font-family="serif" font-size="10" letter-spacing="2" text-anchor="middle">ZONE −17°</text>')
    save('astrographia-b', '\n'.join(out))


def astrographia_c():
    """Gauss's method: the Earth at three dates, the lines of sight, and the orbit they give."""
    out = []
    sx, sy = C, C + 18
    re = 54
    for k in range(12):   # the Sun
        aa = k * 30 * D
        out.append(f'<line x1="{sx + 6 * math.cos(aa):.1f}" y1="{sy + 6 * math.sin(aa):.1f}" x2="{sx + 10 * math.cos(aa):.1f}" y2="{sy + 10 * math.sin(aa):.1f}" stroke="{GOLD}" stroke-width="0.9"/>')
    out.append(f'<circle cx="{sx}" cy="{sy}" r="4.5" fill="{GOLD}"/>')
    out.append(f'<circle cx="{sx}" cy="{sy}" r="{re}" fill="none" stroke="{GOLD}" stroke-width="1"/>')
    # the object's ellipse
    a, e, w = 96, 0.30, 0
    c = a * e; b = a * math.sqrt(1 - e * e)
    ex, ey = sx - c * math.cos(w * D), sy - c * math.sin(w * D)
    out.append(f'<ellipse cx="{ex:.1f}" cy="{ey:.1f}" rx="{a}" ry="{b:.1f}" transform="rotate({w} {ex:.1f} {ey:.1f})" fill="none" stroke="{GOLD}" stroke-width="1.2" stroke-dasharray="5 3"/>')

    def on_ellipse(E):
        x, y = a * math.cos(E), b * math.sin(E)
        return ex + x * math.cos(w * D) - y * math.sin(w * D), ey + x * math.sin(w * D) + y * math.cos(w * D)
    earth = [235, 265, 295]
    obj = [245, 268, 291]
    for i in range(3):
        px, py = sx + re * math.cos(earth[i] * D), sy + re * math.sin(earth[i] * D)
        qx, qy = on_ellipse(obj[i] * D)
        dx, dy = qx - px, qy - py
        out.append(f'<line x1="{px:.1f}" y1="{py:.1f}" x2="{px + dx * 1.18:.1f}" y2="{py + dy * 1.18:.1f}" stroke="{CREAM}" stroke-width="0.8" stroke-opacity="0.8"/>')
        out.append(f'<circle cx="{px:.1f}" cy="{py:.1f}" r="3" fill="{NIGHT}" stroke="{CREAM}" stroke-width="1"/>')
        out.append(f'<circle cx="{qx:.1f}" cy="{qy:.1f}" r="2.4" fill="{CREAM}"/>')
        out.append(f'<text x="{px + 5:.1f}" y="{py + 12:.1f}" fill="{GOLD}" font-family="serif" font-style="italic" font-size="9">t{i + 1}</text>')
    # a few stars of the background
    rnd = random.Random(51)
    for _ in range(45):
        aa, rr = rnd.uniform(0, 2 * math.pi), rnd.uniform(20, RI - 4)
        out.append(f'<circle cx="{C + rr * math.cos(aa):.1f}" cy="{C + rr * math.sin(aa):.1f}" r="{rnd.choice([0.5, 0.7, 0.9]):.1f}" fill="{CREAM}" fill-opacity="0.7"/>')
    save('astrographia-c', '\n'.join(out))


# ---------------------------------------------------------------- the PSF, side to side and in relief

PSF_DEFS = f'''<radialGradient id="psf"><stop offset="0" stop-color="{CREAM}" stop-opacity="0.95"/>
  <stop offset="0.35" stop-color="{CREAM}" stop-opacity="0.45"/><stop offset="1" stop-color="{CREAM}" stop-opacity="0"/></radialGradient>'''


def star_inset(sx, sy, R0=30):
    """The star close up, with its aperture and its ring of sky."""
    out = [f'<circle cx="{sx}" cy="{sy}" r="{R0}" fill="#05080f" stroke="{GOLD}" stroke-width="0.8"/>',
           f'<circle cx="{sx}" cy="{sy}" r="{R0 * 0.37:.1f}" fill="url(#psf)"/><circle cx="{sx}" cy="{sy}" r="{R0 * 0.08:.1f}" fill="{CREAM}"/>']
    for r, d in ((0.27, None), (0.47, '2 2'), (0.70, '2 2')):
        out.append(f'<circle cx="{sx}" cy="{sy}" r="{R0 * r:.1f}" fill="none" stroke="{GOLD}" stroke-width="{1.0 if d is None else 0.6}"'
                   + (f' stroke-dasharray="{d}"' if d else '') + '/>')
    return out


def photometria_profile():
    """The whole profile of a star across its centre: the pixels, the fitted PSF, aperture and sky ring both sides."""
    rnd = random.Random(23)
    out = []
    gx0, gy0, gw, gh = C - 104, C - 48, 208, 132
    cx = gx0 + gw / 2
    sig = 0.085
    ra, s1, s2 = 0.16, 0.27, 0.40   # aperture and sky ring, from the centre, as fractions of the width
    for sgn in (-1, 1):
        x1, x2 = cx + sgn * s1 * gw, cx + sgn * s2 * gw
        out.append(f'<rect x="{min(x1, x2):.1f}" y="{gy0}" width="{abs(x2 - x1):.1f}" height="{gh}" fill="{GOLD}" fill-opacity="0.09"/>')
        for f, dash in ((ra, None), (s1, '3 2'), (s2, '3 2')):
            x = cx + sgn * f * gw
            out.append(f'<line x1="{x:.1f}" y1="{gy0}" x2="{x:.1f}" y2="{gy0 + gh}" stroke="{GOLD}" stroke-width="{1.1 if dash is None else 0.7}"'
                       + (f' stroke-dasharray="{dash}"' if dash else '') + '/>')
    sky = 0.08

    def psf(t):
        return sky + 0.88 * math.exp(-(t / sig) ** 2 / 2)
    for i in range(121):
        t = (i - 60) / 120
        v = psf(t) + rnd.gauss(0, 0.014 + 0.03 * math.exp(-(t / sig) ** 2 / 2))
        h = max(0.0, v) * (gh - 6)
        out.append(f'<rect x="{cx + t * gw - 0.7:.1f}" y="{gy0 + gh - h:.1f}" width="1.4" height="{h:.1f}" fill="{CREAM}" fill-opacity="0.8"/>')
    out.append(polyline([(cx + (i - 100) / 200 * gw, gy0 + gh - psf((i - 100) / 200) * (gh - 6)) for i in range(201)], GOLD, 1.6))
    out.append(f'<line x1="{gx0}" y1="{gy0 + gh}" x2="{gx0 + gw}" y2="{gy0 + gh}" stroke="{GOLD}" stroke-width="1"/>')
    for i in range(-5, 6):
        x = cx + i * gw / 12
        out.append(f'<line x1="{x:.1f}" y1="{gy0 + gh}" x2="{x:.1f}" y2="{gy0 + gh + (4 if i == 0 else 2.5)}" stroke="{GOLD}" stroke-width="0.8"/>')
    out += star_inset(C + 72, C - 76, 26)
    save('photometria-perfil', '\n'.join(out), PSF_DEFS)


def photometria_3d():
    """The PSF in relief: a mesh over the pixels, the aperture and the sky ring drawn on the base."""
    out = []
    n = 25
    sx_, sy_ = 7.0, 2.9      # oblique view: x across, y into the page
    zs = 118
    ox, oy = C, C + 58

    def P(i, j, z):
        u, v = i - n / 2, j - n / 2
        return ox + (u - v) * sx_ * 0.72, oy + (u + v) * sy_ - z * zs

    def z_of(i, j):
        u, v = i - n / 2, j - n / 2
        return 0.86 * math.exp(-(u * u + v * v) / (2 * 2.6 ** 2)) + 0.03 * math.sin(i * 1.7 + j * 2.3) * 0.3

    # the base: aperture and sky ring, seen in the same oblique view
    for r, d, w in ((3.4, None, 1.1), (6.0, '3 2', 0.7), (8.6, '3 2', 0.7)):
        pts = []
        for k in range(73):
            a = k * 5 * D
            pts.append(P(n / 2 + r * math.cos(a), n / 2 + r * math.sin(a), 0))
        out.append(polyline(pts, GOLD, w, dash=d, opacity=0.9))
    # the mesh, back to front so the near lines hide the far ones
    order = sorted(((i, j) for i in range(n) for j in range(n)), key=lambda q: q[0] + q[1])
    for i, j in order:
        quad = [P(i, j, z_of(i, j)), P(i + 1, j, z_of(i + 1, j)), P(i + 1, j + 1, z_of(i + 1, j + 1)), P(i, j + 1, z_of(i, j + 1))]
        zc = (z_of(i, j) + z_of(i + 1, j + 1)) / 2
        d = 'M' + ' L'.join(f'{x:.1f},{y:.1f}' for x, y in quad) + ' Z'
        col = CREAM if zc > 0.35 else GOLD
        out.append(f'<path d="{d}" fill="{NIGHT}" fill-opacity="0.92" stroke="{col}" stroke-width="{0.55 + 0.6 * zc:.2f}" stroke-opacity="{0.55 + 0.45 * min(1, zc * 1.5):.2f}"/>')
    save('photometria-3d', '\n'.join(out))


# ---------------------------------------------------------------- the orbit, with coordinates

def orbit_core(out, sx, sy, re, a, e, w, earth, obj, labels=True):
    for k in range(12):   # the Sun
        aa = k * 30 * D
        out.append(f'<line x1="{sx + 6 * math.cos(aa):.1f}" y1="{sy + 6 * math.sin(aa):.1f}" x2="{sx + 10 * math.cos(aa):.1f}" y2="{sy + 10 * math.sin(aa):.1f}" stroke="{GOLD}" stroke-width="0.9"/>')
    out.append(f'<circle cx="{sx}" cy="{sy}" r="4.5" fill="{GOLD}"/>')
    out.append(f'<circle cx="{sx}" cy="{sy}" r="{re}" fill="none" stroke="{GOLD}" stroke-width="1"/>')
    c = a * e; b = a * math.sqrt(1 - e * e)
    ex, ey = sx - c * math.cos(w * D), sy - c * math.sin(w * D)
    out.append(f'<ellipse cx="{ex:.1f}" cy="{ey:.1f}" rx="{a}" ry="{b:.1f}" transform="rotate({w} {ex:.1f} {ey:.1f})" fill="none" stroke="{GOLD}" stroke-width="1.2" stroke-dasharray="5 3"/>')
    pairs = []
    for i in range(3):
        px, py = sx + re * math.cos(earth[i] * D), sy + re * math.sin(earth[i] * D)
        E = obj[i] * D
        x, y = a * math.cos(E), b * math.sin(E)
        qx, qy = ex + x * math.cos(w * D) - y * math.sin(w * D), ey + x * math.sin(w * D) + y * math.cos(w * D)
        pairs.append((px, py, qx, qy))
        out.append(f'<circle cx="{qx:.1f}" cy="{qy:.1f}" r="2.4" fill="{CREAM}"/>')
        out.append(f'<circle cx="{px:.1f}" cy="{py:.1f}" r="3" fill="{NIGHT}" stroke="{CREAM}" stroke-width="1"/>')
        if labels:
            out.append(f'<text x="{px + 5:.1f}" y="{py + 12:.1f}" fill="{GOLD}" font-family="serif" font-style="italic" font-size="9">t{i + 1}</text>')
    return pairs


def astrographia_sky():
    """The orbit, and in a corner the sky where the object was seen: its track on the α, δ grid."""
    out = []
    pairs = orbit_core(out, C - 22, C + 26, 50, 92, 0.30, 0, [235, 265, 295], [245, 268, 291])
    for px, py, qx, qy in pairs:
        out.insert(0, f'<line x1="{px:.1f}" y1="{py:.1f}" x2="{px + (qx - px) * 1.15:.1f}" y2="{py + (qy - py) * 1.15:.1f}" stroke="{CREAM}" stroke-width="0.8" stroke-opacity="0.8"/>')
    # the inset: a piece of sky with its grid, the track and the three places
    ix, iy, ir = C + 66, C - 60, 38
    g = [f'<circle cx="{ix}" cy="{iy}" r="{ir}" fill="#05080f" stroke="{GOLD}" stroke-width="1"/>',
         f'<clipPath id="inset"><circle cx="{ix}" cy="{iy}" r="{ir - 1}"/></clipPath>', '<g clip-path="url(#inset)">']
    for k in range(-3, 4):   # gently curved hour circles and parallels
        g.append(f'<path d="M{ix + k * 14 - 6:.1f},{iy - ir} Q{ix + k * 14 + 4:.1f},{iy} {ix + k * 14 - 6:.1f},{iy + ir}" fill="none" stroke="{GOLD2}" stroke-width="0.6"/>')
        g.append(f'<path d="M{ix - ir},{iy + k * 13 + 4:.1f} Q{ix},{iy + k * 13 - 4:.1f} {ix + ir},{iy + k * 13 + 4:.1f}" fill="none" stroke="{GOLD2}" stroke-width="0.6"/>')
    rnd = random.Random(61)
    for _ in range(22):
        g.append(f'<circle cx="{ix + rnd.uniform(-ir, ir):.1f}" cy="{iy + rnd.uniform(-ir, ir):.1f}" r="{rnd.choice([0.6, 0.8, 1.1]):.1f}" fill="{CREAM}" fill-opacity="0.8"/>')
    track = [(ix - 22, iy + 14), (ix - 4, iy + 3), (ix + 16, iy - 9)]
    g.append(polyline(track, GOLD, 0.9, dash='2.5 2'))
    for i, (x, y) in enumerate(track):
        g.append(f'<circle cx="{x}" cy="{y}" r="1.9" fill="{CREAM}"/><circle cx="{x}" cy="{y}" r="5" fill="none" stroke="{GOLD}" stroke-width="0.9"/>')
    g.append('</g>')
    g.append(f'<text x="{ix + ir - 8}" y="{iy + ir + 10}" fill="{GOLD}" font-family="serif" font-style="italic" font-size="11">α</text>')
    g.append(f'<text x="{ix - ir - 9}" y="{iy - ir + 12}" fill="{GOLD}" font-family="serif" font-style="italic" font-size="11">δ</text>')
    # the line of sight that leads there
    px, py, qx, qy = pairs[2]
    out += g
    out.append(f'<line x1="{qx:.1f}" y1="{qy:.1f}" x2="{ix - ir * 0.7:.1f}" y2="{iy + ir * 0.7:.1f}" stroke="{GOLD}" stroke-width="0.6" stroke-dasharray="1.5 2"/>')
    save('astrographia-cielo', '\n'.join(out))


def astrographia_ring():
    """The orbit inside a ring of ecliptic longitude: each line of sight read on the scale, as on an armillary."""
    out = []
    sx, sy = C, C + 6
    rr = 112   # the ring of longitudes
    out.append(f'<circle cx="{sx}" cy="{sy}" r="{rr}" fill="none" stroke="{GOLD}" stroke-width="1"/>')
    out.append(f'<circle cx="{sx}" cy="{sy}" r="{rr - 9}" fill="none" stroke="{GOLD}" stroke-width="0.6"/>')
    for k in range(0, 360, 5):
        a = -k * D
        l = 9 if k % 30 == 0 else 5 if k % 10 == 0 else 3
        out.append(f'<line x1="{sx + rr * math.cos(a):.1f}" y1="{sy + rr * math.sin(a):.1f}" x2="{sx + (rr - l) * math.cos(a):.1f}" y2="{sy + (rr - l) * math.sin(a):.1f}" stroke="{GOLD}" stroke-width="{0.9 if k % 30 == 0 else 0.5}"/>')
        if k % 30 == 0:
            out.append(f'<text x="{sx + (rr - 17) * math.cos(a):.1f}" y="{sy + (rr - 17) * math.sin(a) + 3:.1f}" fill="{GOLD}" font-family="serif" font-size="7.5" text-anchor="middle">{k}°</text>')
    pairs = orbit_core(out, sx, sy, 40, 72, 0.32, -20, [215, 245, 275], [228, 248, 268], labels=False)
    for i, (px, py, qx, qy) in enumerate(pairs):
        dx, dy = qx - px, qy - py
        L = math.hypot(dx, dy); dx /= L; dy /= L
        # where the line of sight meets the ring
        bx, by = px - sx, py - sy
        tB = -(bx * dx + by * dy) + math.sqrt((bx * dx + by * dy) ** 2 - (bx * bx + by * by - (rr - 9) ** 2))
        hx, hy = px + dx * tB, py + dy * tB
        out.insert(0, f'<line x1="{px:.1f}" y1="{py:.1f}" x2="{hx:.1f}" y2="{hy:.1f}" stroke="{CREAM}" stroke-width="0.8" stroke-opacity="0.8"/>')
        ang = math.atan2(hy - sy, hx - sx)
        tri = [(hx, hy), (hx - 6 * math.cos(ang) + 3 * math.sin(ang), hy - 6 * math.sin(ang) - 3 * math.cos(ang)),
               (hx - 6 * math.cos(ang) - 3 * math.sin(ang), hy - 6 * math.sin(ang) + 3 * math.cos(ang))]
        out.append(f'<polygon points="{" ".join(f"{x:.1f},{y:.1f}" for x, y in tri)}" fill="{CREAM}"/>')
        out.append(f'<text x="{sx + (rr + 9) * math.cos(ang):.1f}" y="{sy + (rr + 9) * math.sin(ang) + 3:.1f}" fill="{CREAM}" font-family="serif" font-style="italic" font-size="9" text-anchor="middle">λ{i + 1}</text>')
    save('astrographia-anillo', '\n'.join(out))

# ---------------------------------------------------------------- telescopium

def star_profile(w020, w040, eps=0.0, rmax=4.5, n=1024, dp=128):
    """Radial profile of the image of a star, by FFT of the pupil: defocus w020 and spherical w040 (waves, at the edge),
    central obstruction eps. Returns radii in λ/D (0 – rmax) and the intensity, normalised to its own maximum."""
    import numpy as np
    if w020 == 0 and w040 == 0:                   # in focus and perfect: the (obstructed) Airy pattern, exactly
        from scipy.special import j1
        r = np.linspace(1e-6, rmax, 400)
        v = np.pi * r
        a = 2 * j1(v) / v - (eps * eps * 2 * j1(eps * v) / (eps * v) if eps > 0 else 0)
        i = a * a
        return list(r), list(i / i.max())
    y, x = np.mgrid[-n // 2:n // 2, -n // 2:n // 2] / (dp / 2)
    r2 = x * x + y * y
    amp = ((r2 <= 1) & (r2 >= eps * eps)).astype(float)
    field = amp * np.exp(2j * np.pi * (w020 * r2 + w040 * r2 * r2))
    img = np.abs(np.fft.fftshift(np.fft.fft2(np.fft.ifftshift(field)))) ** 2
    px = dp / n                                   # one pixel of the image, in λ/D
    k = int(rmax / px) + 1
    row = img[n // 2, n // 2:n // 2 + k]
    col = img[n // 2:n // 2 + k, n // 2]
    diag = 0.5 * (row + col)                      # two axes, to smooth the sampling
    return [i * px for i in range(k)], list(diag / diag.max())


def star_figure(cx, cy, r, gid, w020, w040, eps, rmax, gamma, spider=0):
    """A star figure as an engraving: its radial profile as a gradient of cream on the dark plate, gold rim; the shadows
    of the spider vanes across a defocused one."""
    rr, ii = star_profile(w020, w040, eps, rmax)
    step = max(1, len(rr) // 200)
    stops = ''.join(f'<stop offset="{rr[i] / rmax:.4f}" stop-color="{CREAM}" stop-opacity="{min(1, ii[i]) ** gamma:.3f}"/>'
                    for i in range(0, len(rr), step))
    defs = f'<radialGradient id="{gid}" cx="{cx}" cy="{cy}" r="{r}" gradientUnits="userSpaceOnUse">{stops}</radialGradient>'
    out = [f'<circle cx="{cx}" cy="{cy}" r="{r}" fill="#05080f"/>', f'<circle cx="{cx}" cy="{cy}" r="{r}" fill="url(#{gid})"/>']
    for k in range(spider):   # the vanes, as dark lines through the disc
        a = (45 + k * 180 / spider) * D
        out.append(f'<line x1="{cx - 0.8 * r * math.cos(a):.1f}" y1="{cy - 0.8 * r * math.sin(a):.1f}" '
                   f'x2="{cx + 0.8 * r * math.cos(a):.1f}" y2="{cy + 0.8 * r * math.sin(a):.1f}" stroke="#05080f" stroke-width="1.3"/>')
    out.append(f'<circle cx="{cx}" cy="{cy}" r="{r}" fill="none" stroke="{GOLD}" stroke-width="1.1"/>')
    return defs, out


def hatched_rect(x, y, w, h, cid):
    """A wall of the tube cut lengthwise: outlined in gold, hatched at 45° as on a drawing in section."""
    out = [f'<clipPath id="{cid}"><rect x="{x:.1f}" y="{y:.1f}" width="{w:.1f}" height="{h:.1f}"/></clipPath>',
           f'<rect x="{x:.1f}" y="{y:.1f}" width="{w:.1f}" height="{h:.1f}" fill="{NIGHT}"/>', f'<g clip-path="url(#{cid})">']
    t = -h
    while t < w + h:
        out.append(f'<line x1="{x + t:.1f}" y1="{y + h:.1f}" x2="{x + t + h:.1f}" y2="{y:.1f}" stroke="{GOLD2}" stroke-width="0.6"/>')
        t += 2.6
    out.append('</g>')
    out.append(f'<rect x="{x:.1f}" y="{y:.1f}" width="{w:.1f}" height="{h:.1f}" fill="none" stroke="{GOLD}" stroke-width="0.9"/>')
    return out


def sky_stars(rnd, n, avoid, out):
    for _ in range(n):
        a, rr = rnd.uniform(0, 2 * math.pi), math.sqrt(rnd.uniform(0.05, 1)) * (RI - 4)
        x, y = C + rr * math.cos(a), C + rr * math.sin(a)
        if any(x0 <= x <= x1 and y0 <= y <= y1 for x0, y0, x1, y1 in avoid):
            continue
        out.append(f'<circle cx="{x:.1f}" cy="{y:.1f}" r="{rnd.choice([0.5, 0.7, 0.9, 1.1]):.1f}" fill="{CREAM}" fill-opacity="0.75"/>')


def figure_row(out, figs, planes, yfig):
    """The three figures under the focus, each tied by a dotted leader to its place on the cone (no words: the
    medallions carry none)."""
    for (fx, fr), (px, py) in zip(figs, planes):
        out.append(f'<line x1="{px:.1f}" y1="{py:.1f}" x2="{fx:.1f}" y2="{yfig - fr - 2:.1f}" stroke="{GOLD}" '
                   f'stroke-width="0.7" stroke-dasharray="1.4 1.8"/>')


def telescopium_b():
    """A refractor cut lengthwise: the doublet, the tube with its baffles and the drawtube, the rays to the focus and
    past it; below, the star as the star test shows it: inside focus, the Airy disc at focus, outside focus. The
    objective is a little undercorrected, so the two defocused figures differ as they do at the eyepiece."""
    rnd = random.Random(17)
    Y = C - 50                    # the axis
    xl, xf = 58, 232              # the objective and the focus
    ha = 21                       # half the aperture
    out, defs = [], []

    def cone(x):                  # half-height of the beam at x
        return ha * abs(xf - x) / (xf - xl)
    # the rays: in from the star, bent by the objective, through the focus and on
    for h in (-ha + 1, -ha / 2, 0, ha / 2, ha - 1):
        x2 = 292
        y2 = Y + h * (xf - x2) / (xf - xl)
        out.append(f'<polyline points="{C - RI:.1f},{Y + h:.1f} {xl + 2:.1f},{Y + h:.1f} {x2},{y2:.1f}" fill="none" '
                   f'stroke="{CREAM}" stroke-width="{0.9 if h == 0 else 0.7}" stroke-opacity="0.85"/>')
    # the tube in section, its baffles and the focuser
    xt, xe, wt = xl - 8, 186, 4.2
    out += hatched_rect(xt, Y - ha - 6 - wt, xe - xt, wt, 'wall1')
    out += hatched_rect(xt, Y + ha + 6, xe - xt, wt, 'wall2')
    for xb in (102, 140):         # knife-edge baffles, just clear of the beam
        hb = cone(xb) + 3
        for s in (-1, 1):
            y0, y1 = Y + s * (ha + 6), Y + s * hb
            out.append(f'<line x1="{xb}" y1="{y0:.1f}" x2="{xb}" y2="{y1:.1f}" stroke="{GOLD}" stroke-width="1.2"/>')
    hd = cone(xe) + 5             # the drawtube, a little out of the tube
    out += hatched_rect(xe - 26, Y - hd - 2.6, 40, 2.6, 'draw1')
    out += hatched_rect(xe - 26, Y + hd, 40, 2.6, 'draw2')
    for s in (-1, 1):             # the end plate of the tube, round the drawtube
        out.append(f'<line x1="{xe:.1f}" y1="{Y + s * (ha + 6 + wt):.1f}" x2="{xe:.1f}" y2="{Y + s * (hd + 2.6):.1f}" '
                   f'stroke="{GOLD}" stroke-width="1.8"/>')
    # the objective: a cemented doublet, crown in front and flint behind, in its cell
    e = ha + 4
    crown = (f'M{xl - 2:.1f},{Y - e:.1f} Q{xl - 11:.1f},{Y:.1f} {xl - 2:.1f},{Y + e:.1f} L{xl + 1:.1f},{Y + e:.1f} '
             f'Q{xl + 8:.1f},{Y:.1f} {xl + 1:.1f},{Y - e:.1f} Z')
    flint = (f'M{xl + 1:.1f},{Y - e:.1f} Q{xl + 8:.1f},{Y:.1f} {xl + 1:.1f},{Y + e:.1f} L{xl + 5.5:.1f},{Y + e:.1f} '
             f'Q{xl + 7:.1f},{Y:.1f} {xl + 5.5:.1f},{Y - e:.1f} Z')
    out.append(f'<path d="{crown}" fill="{GOLD}" fill-opacity="0.22" stroke="{GOLD}" stroke-width="1"/>')
    out.append(f'<path d="{flint}" fill="{GOLD}" fill-opacity="0.45" stroke="{GOLD}" stroke-width="1"/>')
    for s in (-1, 1):
        out.append(f'<rect x="{xl - 6:.1f}" y="{Y + s * (e + 1) - (3 if s < 0 else 0):.1f}" width="13" height="3" fill="{GOLD}"/>')
    # the three planes on the beam: inside focus, focus, outside focus
    planes = []
    for xp in (xf - 30, xf, xf + 30):
        hp = max(cone(xp), 0) + 5
        out.append(f'<line x1="{xp}" y1="{Y - hp:.1f}" x2="{xp}" y2="{Y + hp:.1f}" stroke="{GOLD}" stroke-width="0.9"/>')
        planes.append((xp, Y + hp))
    out.append(star_shape(xf, Y, 3.6, 1.2, CREAM))
    # the figures, as seen in an eyepiece: the defocused ones at ±4 waves, the Airy disc much enlarged
    yfig = C + 50
    figs = [(C - 66, 25), (C, 31), (C + 66, 25)]
    for (fx, fr), w020, rmax, gam, gid in zip(figs, (-4.0, 0.0, 4.0), (19.0, 4.6, 19.0), (0.9, 0.45, 0.9), ('intra', 'airy', 'extra')):
        d, o = star_figure(fx, yfig, fr, gid, w020, 0.4 if w020 else 0.0, 0.0, rmax, gam)
        defs.append(d)
        out += o
    figure_row(out, figs, planes, yfig)
    sky_stars(rnd, 40, [(C - RI, Y - ha - 14, 300, Y + ha + 14), (C - 100, yfig - 34, C + 100, yfig + 44),
                        (C - 100, Y, C + 100, yfig)], out)
    save('telescopium-b', '\n'.join(out), '\n'.join(defs))


def telescopium_c():
    """A Cassegrain cut lengthwise: the secondary on its spider, the rays folded back through the hole of the primary;
    below, its star test, with the shadow of the secondary and of the vanes in the defocused figures."""
    rnd = random.Random(19)
    Y = C - 46
    xs, xp, xf = 96, 230, 266     # secondary, primary, focus behind the primary
    ha, eps = 30, 0.33
    out, defs = [], []
    hs = ha * eps
    # rays: in past the secondary, to the primary, back to the secondary, out through the hole to the focus
    for h in (-ha + 2, -ha * 0.65, ha * 0.65, ha - 2):
        # where the ray meets the secondary, on the way back to the focus
        yb = Y + (h / ha) * hs * 0.85
        out.append(f'<polyline points="{C - RI:.1f},{Y + h:.1f} {xp - 2 - 4 * (h / ha) ** 2:.1f},{Y + h:.1f} {xs + 1:.1f},{yb:.1f} {xf:.1f},{Y:.1f} '
                   f'{xf + 22:.1f},{Y - (yb - Y) * 22 / (xf - xs):.1f}" fill="none" stroke="{CREAM}" stroke-width="0.7" stroke-opacity="0.85"/>')
    # tube walls in section
    wt = 4.2
    out += hatched_rect(52, Y - ha - 5 - wt, xp + 8 - 52, wt, 'cwall1')
    out += hatched_rect(52, Y + ha + 5, xp + 8 - 52, wt, 'cwall2')
    # the primary, concave, with its hole, and its cell
    hh = 7
    for s in (-1, 1):
        y0, y1 = Y + s * hh, Y + s * (ha + 4)
        out.append(f'<path d="M{xp - 1.5 * (hh / ha) ** 2 * 4:.1f},{y0:.1f} Q{xp - 3:.1f},{(y0 + y1) / 2:.1f} {xp - 6:.1f},{y1:.1f} '
                   f'L{xp + 2:.1f},{y1:.1f} L{xp + 2:.1f},{y0:.1f} Z" fill="{GOLD}" fill-opacity="0.35" stroke="{GOLD}" stroke-width="1"/>')
        out.append(f'<line x1="{xp + 2:.1f}" y1="{Y + s * hh:.1f}" x2="{xp + 8:.1f}" y2="{Y + s * hh:.1f}" stroke="{GOLD}" stroke-width="1"/>')
        out.append(f'<line x1="{xp + 8:.1f}" y1="{Y + s * hh:.1f}" x2="{xp + 8:.1f}" y2="{Y + s * (ha + 5 + wt):.1f}" stroke="{GOLD}" stroke-width="1.8"/>')
    # the baffle tube through the hole, and the visual back
    out += hatched_rect(xp - 34, Y - hh - 2.4, 50, 2.4, 'cbaf1')
    out += hatched_rect(xp - 34, Y + hh, 50, 2.4, 'cbaf2')
    # the secondary, convex, on the spider
    out.append(f'<path d="M{xs:.1f},{Y - hs:.1f} Q{xs + 4:.1f},{Y:.1f} {xs:.1f},{Y + hs:.1f} L{xs - 4:.1f},{Y + hs:.1f} L{xs - 4:.1f},{Y - hs:.1f} Z" '
               f'fill="{GOLD}" fill-opacity="0.4" stroke="{GOLD}" stroke-width="1"/>')
    for s in (-1, 1):
        out.append(f'<line x1="{xs - 6:.1f}" y1="{Y + s * hs:.1f}" x2="{xs - 6:.1f}" y2="{Y + s * (ha + 5):.1f}" stroke="{GOLD}" stroke-width="1.4"/>')
    out.append(f'<rect x="{xs - 10:.1f}" y="{Y - hs:.1f}" width="6" height="{2 * hs:.1f}" fill="{GOLD}" fill-opacity="0.6"/>')
    out.append(star_shape(xf, Y, 3.6, 1.2, CREAM))
    yfig = C + 52
    figs = [(C - 66, 25), (C, 31), (C + 66, 25)]
    for (fx, fr), w020, rmax, gam, gid, sp in zip(figs, (-5.0, 0.0, 5.0), (23.0, 4.6, 23.0), (0.8, 0.42, 0.8),
                                                  ('cintra', 'cairy', 'cextra'), (4, 0, 4)):
        d, o = star_figure(fx, yfig, fr, gid, w020, 0.1 if w020 else 0.0, eps, rmax, gam, spider=sp)
        defs.append(d)
        out += o
    planes = [(xf - 8, Y + 6), (xf, Y + 5), (xf + 8, Y + 6)]
    figure_row(out, figs, planes, yfig)
    sky_stars(rnd, 40, [(C - RI, Y - ha - 14, 300, Y + ha + 14), (C - 100, yfig - 34, C + 100, yfig + 44),
                        (C - 100, Y, C + 120, yfig)], out)
    save('telescopium-c', '\n'.join(out), '\n'.join(defs))


def airy_relief(out, ox, oy, sc_xy, sc_z, rmax=3.4, n=48, squash=0.42):
    """The Airy pattern in relief, as a mesh seen obliquely, drawn back to front; the rings stand out as ridges.
    The height is the intensity to the power 0.35, so the faint rings show."""
    from scipy.special import j1
    def z_of(u, v):
        r = math.hypot(u, v) * rmax / (n / 2)
        x = math.pi * max(r, 1e-6)
        return ((2 * j1(x) / x) ** 2) ** 0.35

    def P(i, j):
        u, v = i - n / 2, j - n / 2
        z = z_of(u, v) if math.hypot(u, v) <= n / 2 else 0
        return ox + (u - v) * sc_xy, oy + (u + v) * sc_xy * squash - z * sc_z, z
    order = sorted(((i, j) for i in range(n) for j in range(n)), key=lambda q: q[0] + q[1])
    for i, j in order:
        if math.hypot(i + 0.5 - n / 2, j + 0.5 - n / 2) > n / 2:
            continue
        q = [P(i, j), P(i + 1, j), P(i + 1, j + 1), P(i, j + 1)]
        zc = sum(p[2] for p in q) / 4
        d = 'M' + ' L'.join(f'{x:.1f},{y:.1f}' for x, y, _ in q) + ' Z'
        col = CREAM if zc > 0.45 else GOLD
        out.append(f'<path d="{d}" fill="{NIGHT}" fill-opacity="0.94" stroke="{col}" stroke-width="{0.45 + 0.5 * zc:.2f}" '
                   f'stroke-opacity="{0.5 + 0.5 * min(1, zc * 1.4):.2f}"/>')


def telescopium():
    """The refractor and its rays above; below, the Airy disc at the focus in relief, with its rings as ridges."""
    rnd = random.Random(23)
    Y = C - 58
    xl, xf = 62, 236
    ha = 18
    out = []

    def cone(x):
        return ha * abs(xf - x) / (xf - xl)
    for h in (-ha + 1, -ha / 2, 0, ha / 2, ha - 1):
        x2 = 290
        out.append(f'<polyline points="{C - RI:.1f},{Y + h:.1f} {xl + 2:.1f},{Y + h:.1f} {x2},{Y + h * (xf - x2) / (xf - xl):.1f}" '
                   f'fill="none" stroke="{CREAM}" stroke-width="0.7" stroke-opacity="0.85"/>')
    xt, xe, wt = xl - 8, 190, 3.6
    out += hatched_rect(xt, Y - ha - 5 - wt, xe - xt, wt, 'cw1')
    out += hatched_rect(xt, Y + ha + 5, xe - xt, wt, 'cw2')
    for xb in (106, 146):
        hb = cone(xb) + 3
        for sgn in (-1, 1):
            out.append(f'<line x1="{xb}" y1="{Y + sgn * (ha + 5):.1f}" x2="{xb}" y2="{Y + sgn * hb:.1f}" stroke="{GOLD}" stroke-width="1.1"/>')
    hd = cone(xe) + 4
    out += hatched_rect(xe - 22, Y - hd - 2.4, 34, 2.4, 'cd1')
    out += hatched_rect(xe - 22, Y + hd, 34, 2.4, 'cd2')
    for sgn in (-1, 1):
        out.append(f'<line x1="{xe}" y1="{Y + sgn * (ha + 5 + wt):.1f}" x2="{xe}" y2="{Y + sgn * (hd + 2.4):.1f}" stroke="{GOLD}" stroke-width="1.6"/>')
    e = ha + 4
    out.append(f'<path d="M{xl - 2},{Y - e} Q{xl - 10},{Y} {xl - 2},{Y + e} L{xl + 1},{Y + e} Q{xl + 7},{Y} {xl + 1},{Y - e} Z" '
               f'fill="{GOLD}" fill-opacity="0.22" stroke="{GOLD}" stroke-width="1"/>')
    out.append(f'<path d="M{xl + 1},{Y - e} Q{xl + 7},{Y} {xl + 1},{Y + e} L{xl + 5},{Y + e} Q{xl + 6.5},{Y} {xl + 5},{Y - e} Z" '
               f'fill="{GOLD}" fill-opacity="0.45" stroke="{GOLD}" stroke-width="1"/>')
    out.append(star_shape(xf, Y, 3.4, 1.1, CREAM))
    # the relief, under the focus, tied to its peak by a dotted line
    ox, oy = C, C + 66
    out.append(f'<line x1="{xf}" y1="{Y + 5}" x2="{ox + 4}" y2="{oy - 96}" stroke="{GOLD}" stroke-width="0.7" stroke-dasharray="1.4 1.8"/>')
    airy_relief(out, ox, oy, 3.0, 76)
    sky_stars(rnd, 36, [(C - RI, Y - ha - 14, 300, Y + ha + 14), (C - 110, Y + 20, C + 110, C + 130)], out)
    save('telescopium', '\n'.join(out))


def star_figure_tilted(cx, cy, rx, ry, gid, w020, w040, rmax, gamma):
    """A defocused star lying on the plane of the relief: its profile as a gradient on an ellipse."""
    rr, ii = star_profile(w020, w040, 0.0, rmax)
    step = max(1, len(rr) // 200)
    stops = ''.join(f'<stop offset="{rr[i] / rmax:.4f}" stop-color="{CREAM}" stop-opacity="{min(1, ii[i]) ** gamma:.3f}"/>'
                    for i in range(0, len(rr), step))
    k = ry / rx
    defs = (f'<radialGradient id="{gid}" cx="{cx}" cy="{cy / k:.3f}" r="{rx}" gradientUnits="userSpaceOnUse" '
            f'gradientTransform="scale(1 {k:.4f})">{stops}</radialGradient>')
    out = [f'<ellipse cx="{cx}" cy="{cy}" rx="{rx}" ry="{ry}" fill="#05080f"/>',
           f'<ellipse cx="{cx}" cy="{cy}" rx="{rx}" ry="{ry}" fill="url(#{gid})"/>',
           f'<ellipse cx="{cx}" cy="{cy}" rx="{rx}" ry="{ry}" fill="none" stroke="{GOLD}" stroke-width="1.1"/>']
    return defs, out


def telescopium_d():
    """The star test alone: the Airy disc in relief in the middle, and on each side the star out of focus, inside
    and outside, as round figures (a little undercorrected, so they differ)."""
    rnd = random.Random(29)
    out, defs = [], []
    for fx, w020, gid in ((C - 94, -4.0, "dintra"), (C + 94, 4.0, "dextra")):
        d, o = star_figure(fx, C + 18, 32, gid, w020, 0.4, 0.0, 19.0, 0.9)
        defs.append(d)
        out += o
    airy_relief(out, C, C + 32, 2.05, 100)
    sky_stars(rnd, 44, [(C - 128, C - 20, C + 128, C + 60), (C - 70, C - 80, C + 70, C + 80)], out)
    save('telescopium-d', '\n'.join(out), '\n'.join(defs))


def telescopium_e():
    """The star test alone, on one plane: the Airy disc in relief in the middle and the star inside and outside focus
    lying flat on either side of it, in the same oblique view."""
    rnd = random.Random(31)
    out, defs = [], []
    sq = 0.62
    for fx, w020, gid in ((C - 90, -4.0, 'eintra'), (C + 90, 4.0, 'eextra')):
        d, o = star_figure_tilted(fx, C + 44, 34, 34 * sq, gid, w020, 0.4, 19.0, 0.9)
        defs.append(d)
        out += o
    airy_relief(out, C, C + 44, 1.75, 84, squash=sq * 0.71)
    sky_stars(rnd, 50, [(C - 130, C - 80, C + 130, C + 70)], out)
    save('telescopium-e', '\n'.join(out), '\n'.join(defs))


GREY_HI, GREY_LO = '#f2f2f2', '#9a9a9a'


def star_photo(cx, cy, r, gid, w020, w040, rmax, gamma):
    """A star as a black-and-white photograph: its profile in white on black, in a round frame."""
    rr, ii = star_profile(w020, w040, 0.0, rmax)
    step = max(1, len(rr) // 200)
    stops = ''.join(f'<stop offset="{rr[i] / rmax:.4f}" stop-color="#ffffff" stop-opacity="{min(1, ii[i]) ** gamma:.3f}"/>'
                    for i in range(0, len(rr), step))
    defs = f'<radialGradient id="{gid}" cx="{cx}" cy="{cy}" r="{r}" gradientUnits="userSpaceOnUse">{stops}</radialGradient>'
    out = [f'<circle cx="{cx}" cy="{cy}" r="{r}" fill="#000000"/>', f'<circle cx="{cx}" cy="{cy}" r="{r}" fill="url(#{gid})"/>',
           f'<circle cx="{cx}" cy="{cy}" r="{r}" fill="none" stroke="{GOLD}" stroke-width="1.1"/>']
    return defs, out


def telescopium_f():
    """The star test as photographs, in black and white: inside focus, the Airy disc at focus, outside focus."""
    rnd = random.Random(37)
    out, defs = [], []
    for fx, w020, rmax, gam, r, gid in ((C - 84, -4.0, 19.0, 0.9, 36, 'fintra'), (C, 0.0, 4.6, 0.42, 36, 'fairy'),
                                        (C + 84, 4.0, 19.0, 0.9, 36, 'fextra')):
        d, o = star_photo(fx, C, r, gid, w020, 0.4 if w020 else 0.0, rmax, gam)
        defs.append(d)
        out += o
    sky_stars(rnd, 46, [(C - 124, C - 42, C + 124, C + 42)], out)
    save('telescopium-f', '\n'.join(out), '\n'.join(defs))


def airy_relief_bw(out, ox, oy, sc_xy, sc_z, rmax=6.4, n=72, squash=0.42):
    """The Airy pattern in relief out to several rings, drawn in grey on black like a plotted surface."""
    from scipy.special import j1

    def z_of(u, v):
        x = math.pi * max(math.hypot(u, v) * rmax / (n / 2), 1e-6)
        return ((2 * j1(x) / x) ** 2) ** 0.3

    def P(i, j):
        u, v = i - n / 2, j - n / 2
        z = z_of(u, v) if math.hypot(u, v) <= n / 2 else 0
        return ox + (u - v) * sc_xy, oy + (u + v) * sc_xy * squash - z * sc_z, z
    for i, j in sorted(((i, j) for i in range(n) for j in range(n)), key=lambda q: q[0] + q[1]):
        if math.hypot(i + 0.5 - n / 2, j + 0.5 - n / 2) > n / 2:
            continue
        q = [P(i, j), P(i + 1, j), P(i + 1, j + 1), P(i, j + 1)]
        zc = sum(p[2] for p in q) / 4
        d = 'M' + ' L'.join(f'{x:.1f},{y:.1f}' for x, y, _ in q) + ' Z'
        col = GREY_HI if zc > 0.35 else GREY_LO
        out.append(f'<path d="{d}" fill="#05070b" fill-opacity="0.95" stroke="{col}" stroke-width="{0.35 + 0.5 * zc:.2f}" '
                   f'stroke-opacity="{0.45 + 0.55 * min(1, zc * 1.4):.2f}"/>')


def telescopium_g():
    """A wide Airy pattern in relief, in black and white, with the cone of rays coming down behind it to the focus."""
    out = []
    ox, oy, sz = C, C + 58, 104
    peak = (ox, oy - sz)
    # the rays: a converging cone, as from an objective above, through the focus and a little on
    for k in range(-5, 6):
        x0 = C + k * 13
        y0 = C - math.sqrt(max(RI * RI - (x0 - C) ** 2, 0)) - 2
        dx, dy = peak[0] - x0, peak[1] - y0
        out.append(f'<line x1="{x0:.1f}" y1="{y0:.1f}" x2="{peak[0] + dx * 0.3:.1f}" y2="{peak[1] + dy * 0.3:.1f}" '
                   f'stroke="#d8d8d8" stroke-width="{0.9 if k == 0 else 0.6}" stroke-opacity="0.7"/>')
    airy_relief_bw(out, ox, oy, 1.85, sz)
    save('telescopium-g', '\n'.join(out))


def airy_surface(out, ox, oy, sc_xy, sc_z, rmax=4.2, n=96, squash=0.42, nr=64, na=112):
    """The Airy pattern as a shaded surface in grey tones, on a polar mesh (so its rim is round): each facet lit from
    in front and to the left, brighter with height; no wire lines, like a rendered plot."""
    from scipy.special import j1
    R = n / 2                                  # radius of the surface, in the units of sc_xy

    def z_of(r):
        x = math.pi * max(r * rmax / R, 1e-6)
        return ((2 * j1(x) / x) ** 2) ** 0.33

    def P(r, a):
        u, v = r * math.cos(a), r * math.sin(a)
        return ox + (u - v) * sc_xy, oy + (u + v) * sc_xy * squash - z_of(r) * sc_z
    lx, ly, lz = 0.62, 0.20, 0.76             # the light, from in front and to the left
    hs = sc_z / (sc_xy * 2)
    facets = []
    for k in range(nr):
        r0, r1 = R * (k / nr) ** 1.0, R * ((k + 1) / nr)
        for m in range(na):
            a0, a1 = 2 * math.pi * m / na, 2 * math.pi * (m + 1) / na
            rc, ac = (r0 + r1) / 2, (a0 + a1) / 2
            dzdr = (z_of(r1) - z_of(r0)) / (r1 - r0) * hs
            nx, ny, nz = -dzdr * math.cos(ac), -dzdr * math.sin(ac), 1.0
            nn = math.sqrt(nx * nx + ny * ny + nz * nz)
            lam = max(0.0, (nx * lx + ny * ly + nz * lz) / nn)
            zc = z_of(rc)
            g = min(1.0, 0.06 + 0.30 * zc + 0.78 * lam ** 2)
            depth = rc * (math.cos(ac) + math.sin(ac))
            facets.append((depth, [P(r0, a0), P(r1, a0), P(r1, a1), P(r0, a1)], g))
    for _, q, g in sorted(facets, key=lambda f: f[0]):
        c = int(255 * g)
        col = f'#{c:02x}{c:02x}{c:02x}'
        d = 'M' + ' L'.join(f'{x:.2f},{y:.2f}' for x, y in q) + ' Z'
        out.append(f'<path d="{d}" fill="{col}" stroke="{col}" stroke-width="0.4"/>')


def telescopium_h():
    """The Airy pattern as a shaded grey surface in the middle, and on each side the star inside and outside focus as
    black-and-white photographs."""
    rnd = random.Random(43)
    out, defs = [], []
    for fx, w020, gid in ((C - 96, -4.0, 'hintra'), (C + 96, 4.0, 'hextra')):
        d, o = star_photo(fx, C + 16, 30, gid, w020, 0.4, 19.0, 0.9)
        defs.append(d)
        out += o
    airy_surface(out, C, C + 40, 1.0, 92)
    sky_stars(rnd, 44, [(C - 128, C - 24, C + 128, C + 56), (C - 70, C - 80, C + 70, C + 80)], out)
    save('telescopium-h', '\n'.join(out), '\n'.join(defs))


def airy2(x, y, stars):
    """Intensity of several Airy patterns (unobstructed) at (x, y), in λ/D: stars is a list of (x0, y0, brightness)."""
    from scipy.special import j1
    t = 0.0
    for x0, y0, b in stars:
        v = math.pi * max(math.hypot(x - x0, y - y0), 1e-6)
        t += b * (2 * j1(v) / v) ** 2
    return t


BINARY = [(-0.95, 0.0, 1.0), (0.95, 0.0, 0.75)]     # a double just resolved: 1.9 λ/D apart, the companion fainter


def binary_surface(out, ox, oy, rad, sc_z, rmax=6.0, nr=100, na=150, squash=0.45, stars=BINARY, gamma=0.5):
    """A double star in relief: the two Airy patterns as one smooth, shaded grey surface (no wire lines), on a round
    base of radius rad pixels that reaches rmax λ/D. The pair lies along the screen's horizontal."""
    def z_of(u, v):                     # u along the pair, v across it, in λ/D
        return airy2(u, v, stars) ** gamma

    def P(r, a):
        u, v = r * math.cos(a), r * math.sin(a)
        return ox + u / rmax * rad, oy + v / rmax * rad * squash - z_of(u, v) * sc_z
    L = (-0.45, 0.55, 0.70)              # the light: from the left and from in front
    k = sc_z / rad * rmax                # height of the surface in λ/D units, for the normals
    facets = []
    for i in range(nr):
        r0, r1 = rmax * (i / nr) ** 1.15, rmax * ((i + 1) / nr) ** 1.15
        for m in range(na):
            a0, a1 = 2 * math.pi * m / na, 2 * math.pi * (m + 1) / na
            rc, ac = (r0 + r1) / 2, (a0 + a1) / 2
            u, v = rc * math.cos(ac), rc * math.sin(ac)
            h = 0.02
            gx = (z_of(u + h, v) - z_of(u - h, v)) / (2 * h) * k
            gy = (z_of(u, v + h) - z_of(u, v - h)) / (2 * h) * k
            n = (-gx, -gy, 1.0)
            nn = math.sqrt(n[0] ** 2 + n[1] ** 2 + 1)
            lam = max(0.0, (n[0] * L[0] + n[1] * L[1] + n[2] * L[2]) / nn)
            zc = z_of(u, v)
            g = min(1.0, 0.07 + 0.28 * zc + 0.72 * lam ** 2.2)
            facets.append((v, [P(r0, a0), P(r1, a0), P(r1, a1), P(r0, a1)], g))
    for _, q, g in sorted(facets, key=lambda f: f[0]):      # far (small v, up the screen) first
        c = int(255 * g)
        col = f'#{c:02x}{c:02x}{c:02x}'
        out.append(f'<path d="M{q[0][0]:.1f},{q[0][1]:.1f} L{q[1][0]:.1f},{q[1][1]:.1f} L{q[2][0]:.1f},{q[2][1]:.1f} '
                   f'L{q[3][0]:.1f},{q[3][1]:.1f} Z" fill="{col}" stroke="{col}" stroke-width="0.4"/>')


def png_data_uri(rows):
    """A grey PNG (rows of 0–255) as a data: URI, written by hand (zlib only), so splash_art needs no imaging library."""
    import base64, struct, zlib
    h, w = len(rows), len(rows[0])
    raw = b''.join(b'\x00' + bytes(r) for r in rows)
    def chunk(t, d):
        return struct.pack('>I', len(d)) + t + d + struct.pack('>I', zlib.crc32(t + d) & 0xffffffff)
    png = b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', struct.pack('>IIBBBBB', w, h, 8, 0, 0, 0, 0)) + \
          chunk(b'IDAT', zlib.compress(raw, 9)) + chunk(b'IEND', b'')
    return 'data:image/png;base64,' + base64.b64encode(png).decode()


def telescopium_i():
    """A double star in relief: two Airy patterns, just resolved, as one smooth grey surface reaching out over several
    rings, like the plots of the textbooks."""
    rnd = random.Random(47)
    out = []
    sky_stars(rnd, 40, [(C - 132, C - 40, C + 132, C + 132)], out)
    binary_surface(out, C, C + 26, 120, 104)
    save('telescopium-i', '\n'.join(out))


def telescopium_j():
    """A double star as the eyepiece shows it, in black and white: the two Airy discs overexposed, their rings crossing."""
    import numpy as np
    from scipy.special import j1
    N, half = 528, 5.2                                     # pixels across (twice the drawing), and λ/D from the centre
    y, x = (np.mgrid[0:N, 0:N] + 0.5) / N * 2 * half - half
    img = np.zeros((N, N))
    for x0, y0, b in BINARY:
        v = np.pi * np.maximum(np.hypot(x - x0, y - y0), 1e-6)
        img += b * (2 * j1(v) / v) ** 2
    t = np.clip(img * 30.0, 0, 1) ** 0.6                     # overexposed like a photograph, the rings brought up
    rows = (t * 255).astype(np.uint8).tolist()
    out = [f'<rect x="{C - RI}" y="{C - RI}" width="{2 * RI}" height="{2 * RI}" fill="#000"/>',
           f'<image x="{C - RI}" y="{C - RI}" width="{2 * RI}" height="{2 * RI}" href="{png_data_uri(rows)}"/>']
    save('telescopium-j', '\n'.join(out))


if __name__ == '__main__':
    uranographia(); photometria(); astrographia(); heliographia(); selenographia(); telescopium()
    photometria_b(); photometria_c(); astrographia_b(); astrographia_c(); telescopium_b(); telescopium_c(); telescopium_d(); telescopium_e(); telescopium_f(); telescopium_g(); telescopium_h(); telescopium_i(); telescopium_j()
    photometria_profile(); photometria_3d(); astrographia_sky(); astrographia_ring()
    print('medallions in', OUT)

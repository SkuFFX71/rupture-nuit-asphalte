"""Build the Blacklist career (career.json) for the regional runtime package.

Reads the race routes of the browser version (bfc/data/career-races.json) and the
authored Blacklist (unreal/Career/blacklist.json). Every route point gets its ground
height from the regional chunks, so the Unreal game can place markers and rivals
before the terrain around them is streamed.
"""
import pathlib, json, struct, zlib, math, sys
from functools import lru_cache

folder = pathlib.Path(sys.argv[1])
repo = pathlib.Path(__file__).resolve().parents[2]
races = json.loads((repo / 'bfc/data/career-races.json').read_text(encoding='utf-8'))
blacklist = json.loads((repo / 'unreal/Career/blacklist.json').read_text(encoding='utf-8'))
region = json.loads((folder / 'index.json').read_text())
available = {(c['x'], c['z']) for c in region['chunks']}
CHUNK = 4000


@lru_cache(maxsize=64)
def heights(x, z):
    raw = (folder / f'{x}_{z}.rup').read_bytes()
    b = zlib.decompress(raw[4:])
    return struct.unpack_from('<4225h', b, 16)


def height(east, north):
    cx, cz = math.floor(east / CHUNK), math.floor(north / CHUNK)
    if (cx, cz) not in available:
        return None
    h = heights(cx, cz)
    x, z = east - cx * CHUNK, north - cz * CHUNK
    u = max(0, min(64, x / 62.5)); v = max(0, min(64, z / 62.5))
    i = min(63, int(u)); j = min(63, int(v)); u -= i; v -= j; k = j * 65 + i
    return .1 * ((1 - u - v) * h[k] + u * h[k + 1] + v * h[k + 65] if u + v <= 1
                 else (u + v - 1) * h[k + 66] + (1 - v) * h[k + 1] + (1 - u) * h[k + 65])


def resample(points, step=12.0):
    """Even spacing keeps rival speed and checkpoint progress stable."""
    out = [points[0]]
    carry = 0.0
    for (ax, az), (bx, bz) in zip(points, points[1:]):
        seg = math.hypot(bx - ax, bz - az)
        d = step - carry
        while d < seg:
            t = d / seg
            out.append((ax + (bx - ax) * t, az + (bz - az) * t))
            d += step
        carry = seg - (d - step)
    if math.hypot(out[-1][0] - points[-1][0], out[-1][1] - points[-1][1]) > 1:
        out.append(tuple(points[-1]))
    return out


def event(race, kind, reverse=False, rival=None):
    pts = [tuple(p) for p in race['points']]
    if reverse:
        pts.reverse()
    pts = resample(pts)
    rows = []
    for e, n in pts:
        h = height(e, n)
        if h is None:
            raise RuntimeError(f"{race['id']}: route outside the regional package at {e:.0f},{n:.0f}")
        rows.append([round(e, 2), round(n, 2), round(h, 2)])
    length = sum(math.hypot(b[0] - a[0], b[1] - a[1]) for a, b in zip(rows, rows[1:]))
    out = {
        'id': race['id'] + ('-retour' if reverse else ''),
        'name': race['name'] + (' (retour)' if reverse else ''),
        'city': race['city'],
        'kind': kind,
        'purse': race['purse'] + (150 if reverse else 0),
        'pace': race['pace'],
        'length': round(length, 1),
        'points': rows,
    }
    if rival:
        out['rival'] = rival
    return out


by_id = {r['id']: r for r in races}
prologue = blacklist['prologue']
regular = [r for r in races if not r['duel']]
events = [event(by_id[i], 'prologue') for i in prologue]
events += [event(r, 'event') for r in regular if r['id'] not in prologue]
events += [event(r, 'event', reverse=True) for r in regular]
for rival in blacklist['rivals']:
    events.append(event(by_id[rival['duel']], 'duel', rival=rival['rank']))

regular_count = sum(e['kind'] in ('prologue', 'event') for e in events)
for rival in blacklist['rivals']:
    assert rival['wins'] <= regular_count, (rival['name'], 'needs more events than exist')
ranks = [r['rank'] for r in blacklist['rivals']]
assert ranks == sorted(ranks, reverse=True) and ranks[-1] == 1, 'Blacklist must run from the last rank to #1'

# Garages: on the road at the main towns (same snapped points as the travel destinations).
GARAGE_TOWNS = ['L’Abergement-Sainte-Colombe', 'Chalon-sur-Saône', 'Dijon', 'Beaune', 'Mâcon', 'Lons-le-Saunier',
                'Besançon', 'Dole', 'Auxerre', 'Nevers', 'Le Creusot', 'Belfort', 'Vesoul']
GARAGE_NAMES = {'L’Abergement-Sainte-Colombe': 'Garage de la Bresse', 'Auxerre': "Garage d'Auxerre", 'Le Creusot': 'Garage du Creusot'}
garages = []
destinations_file = folder / 'destinations.json'
if destinations_file.exists():
    by_name = {d['name']: d for d in json.loads(destinations_file.read_text(encoding='utf-8'))}
    for town in GARAGE_TOWNS:
        d = by_name.get(town)
        if d:
            garages.append({'name': GARAGE_NAMES.get(town, 'Garage de ' + town), 'town': town, 'east': d['east'], 'north': d['north'], 'height': d['height'],
                            'dirEast': d['dirEast'], 'dirNorth': d['dirNorth']})
career = {'version': 1, 'blacklist': blacklist, 'events': events, 'garages': garages}
cars = repo / 'unreal/Career/cars.json'
(folder / 'cars.json').write_bytes(cars.read_bytes())
(folder / 'career.json').write_text(json.dumps(career, ensure_ascii=False, separators=(',', ':')), encoding='utf-8')
region['career'] = len(events)
(folder / 'index.json').write_text(json.dumps(region, separators=(',', ':')), encoding='utf-8')
print('Career:', len(events), 'events,', regular_count, 'street races,', len(blacklist['rivals']), 'Blacklist rivals,', len(garages), 'garages')

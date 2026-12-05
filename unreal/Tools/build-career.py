"""Build the Blacklist career (career.json) for the regional runtime package.

Reads the race routes of the browser version (bfc/data/career-races.json) and the
authored Blacklist (unreal/Career/blacklist.json). Every route point gets its ground
height from the regional chunks, so the Unreal game can place markers and rivals
before the terrain around them is streamed.
"""
import pathlib, json, struct, zlib, math, sys
sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent))
import career_routes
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
street = [event(r, 'event') for r in regular if r['id'] not in prologue]
street += [event(r, 'event', reverse=True) for r in regular]

# More street races between the Blacklist duels: routes generated on the real road network.
destinations_file = folder / 'destinations.json'
towns = []
if destinations_file.exists():
    towns = [(d['name'], d['east'], d['north']) for d in json.loads(destinations_file.read_text(encoding='utf-8'))]
avoid = [tuple(r['points'][0]) for r in races]
generated = career_routes.generate(folder, towns, avoid, 2)
start = next(((e, n) for name, e, n in towns if name.startswith('L’Abergement')), (3277, -40012))
WANTED = 6 * 4 - len(street)
# Spread over the map: one route per town first, then a second in the biggest towns.
picked, seen_towns = [], set()
for g in generated + generated:
    if len(picked) >= WANTED:
        break
    if g in picked or (g['town'] in seen_towns and len(seen_towns) < len({x['town'] for x in generated})):
        continue
    picked.append(g); seen_towns.add(g['town'])
MODES = {'sprint': 'Sprint', 'radar': 'Radars', 'chrono': 'Chrono'}
def of(town):
    return ("d'" if town[0] in 'AEIOUÉ' else 'du ' if town.startswith('Le ') else 'de ') + (town[3:] if town.startswith('Le ') else town)
for n, g in enumerate(picked):
    street.append(event({'id': f"rue-{n + 1:02d}", 'name': g['town'], 'city': g['town'], 'purse': 0, 'pace': 0,
                         'points': g['points'], 'duel': False}, 'event'))
# Six tiers of four races, unlocked one by one as Blacklist rivals fall; further from home = harder.
street.sort(key=lambda e: math.dist(e['points'][0][:2], start))
names_used = set()
for i, e in enumerate(street):
    tier = min(5, i // 4)
    e['tier'] = tier
    e['mode'] = ['sprint', 'radar', 'sprint', 'chrono'][(i + tier) % 4]
    # Difficulty and prize follow the tier, whatever the route's origin.
    e['pace'] = max(e['pace'], 62 + 8 * tier)
    e['purse'] = max(e['purse'], 900 + 450 * tier)
    if e['id'].startswith('rue-'):
        base = f"{MODES[e['mode']]} {of(e['city'])}"
        e['name'] = base if base not in names_used else base + ' II'
        names_used.add(e['name'])
    if e['mode'] == 'radar':
        # Three speed cameras spread along the route.
        e['radars'] = [round(e['length'] * f, 1) for f in (.3, .6, .88)]
for e in events:
    e['tier'] = 0; e['mode'] = 'sprint'
events += street
for rival in blacklist['rivals']:
    d = event(by_id[rival['duel']], 'duel', rival=rival['rank'])
    d['tier'] = 0; d['mode'] = 'sprint'
    events.append(d)

regular_count = sum(e['kind'] in ('prologue', 'event') for e in events)
for rival in blacklist['rivals']:
    assert rival['wins'] <= regular_count, (rival['name'], 'needs more events than exist')
ranks = [r['rank'] for r in blacklist['rivals']]
assert ranks == sorted(ranks, reverse=True) and ranks[-1] == 1, 'Blacklist must run from the last rank to #1'

# Garages at the location of real car workshops (OpenStreetMap shops in bfc/data/landmarks.json.gz),
# snapped to the nearest road. Real business names and brands are not used in the game.
import gzip, re
GARAGE_TOWNS = ['Chalon-sur-Saône', 'Dijon', 'Beaune', 'Mâcon', 'Lons-le-Saunier', 'Besançon', 'Dole',
                'Auxerre', 'Nevers', 'Le Creusot', 'Belfort', 'Vesoul', 'Louhans', 'Autun', 'Montceau-les-Mines', 'Pontarlier']
WORKSHOP = re.compile(r'\b(garage|carrosserie|m[ée]canique)\b', re.I)
places = json.load(gzip.open(repo / 'bfc/data/landmarks.json.gz'))['places']
by_town, fallback = {}, {}
AUTO = re.compile(r'\b(auto|automobiles?|pneus?)\b', re.I)
for pid, east, north, kind, name, town, *_ in places:
    if kind == 'shop' and WORKSHOP.search(name):
        by_town.setdefault(town, []).append((east, north))
    elif kind == 'shop' and AUTO.search(name):
        fallback.setdefault(town, []).append((east, north))
destinations = {}
if destinations_file.exists():
    destinations = {d['name']: d for d in json.loads(destinations_file.read_text(encoding='utf-8'))}
def garage_name(town):
    return "Garage d'" + town if town[0] in 'AEIOUÉ' else 'Garage du ' + town[3:] if town.startswith('Le ') else 'Garage de ' + town
garages = []
for town in GARAGE_TOWNS:
    shops = by_town.get(town, []) + fallback.get(town, [])
    if not shops:
        continue
    centre = destinations.get(town)
    ref = (centre['east'], centre['north']) if centre else shops[0]
    # The workshop closest to the town centre that sits next to a road of the package.
    for east, north in sorted(shops, key=lambda p: math.dist(p, ref)):
        if (math.floor(east / CHUNK), math.floor(north / CHUNK)) not in available:
            continue
        road = career_routes.nearest_road(folder, east, north)
        if not road:
            continue
        _, (re_, rn), (de, dn) = road
        h = height(re_, rn)
        if h is None:
            continue
        garages.append({'name': garage_name(town), 'town': town, 'east': round(re_, 2), 'north': round(rn, 2),
                        'height': round(h, 2), 'dirEast': round(de, 5), 'dirNorth': round(dn, 5)})
        break
# The player's own hideout starts at home (L’Abergement-Sainte-Colombe); it can be moved in game.
home = destinations.get('L’Abergement-Sainte-Colombe')
home = {'name': 'Ma planque', 'east': home['east'], 'north': home['north'], 'height': home['height'],
        'dirEast': home['dirEast'], 'dirNorth': home['dirNorth']} if home else None
career = {'version': 1, 'blacklist': blacklist, 'events': events, 'garages': garages, 'home': home}
cars = repo / 'unreal/Career/cars.json'
(folder / 'cars.json').write_bytes(cars.read_bytes())
(folder / 'career.json').write_text(json.dumps(career, ensure_ascii=False, separators=(',', ':')), encoding='utf-8')
region['career'] = len(events)
(folder / 'index.json').write_text(json.dumps(region, separators=(',', ':')), encoding='utf-8')
print('Career:', len(events), 'events,', regular_count, 'street races,', len(blacklist['rivals']), 'Blacklist rivals,', len(garages), 'garages')

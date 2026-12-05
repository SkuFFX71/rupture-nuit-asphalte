"""Street-race routes generated on the real road network around the towns of the region."""
import json, math, random, struct, zlib

CHUNK = 4000


def _segments(folder, cx, cz):
    f = folder / f'{cx}_{cz}.rup'
    if not f.exists():
        return []
    b = zlib.decompress(f.read_bytes()[4:])
    n = struct.unpack_from('<I', b, 4)[0]
    off = 16 + 65 * 65 * 2
    out = []
    for ax, az, bx, bz, meta in struct.iter_unpack('<HHHHI', b[off:off + n * 12]):
        kind = meta & 255; flags = meta >> 24; width = ((meta >> 8) & 255) * .1; surface = (meta >> 16) & 255
        # Paved roads wide enough for racing, no tracks, footways, tunnels or private access.
        if (ax, az) == (bx, bz) or flags & 5 or kind < 2 or kind > 7 or surface in (1, 2) or width < 5:
            continue
        out.append(((cx * CHUNK + ax / 4, cz * CHUNK + az / 4), (cx * CHUNK + bx / 4, cz * CHUNK + bz / 4), width))
    return out


def road_graph(folder, east, north):
    cx, cz = math.floor(east / CHUNK), math.floor(north / CHUNK)
    graph = {}
    key = lambda p: (round(p[0] * 2) / 2, round(p[1] * 2) / 2)
    for dx in (-1, 0, 1):
        for dz in (-1, 0, 1):
            for a, b, w in _segments(folder, cx + dx, cz + dz):
                a, b = key(a), key(b)
                graph.setdefault(a, {})[b] = w
                graph.setdefault(b, {})[a] = w
    return graph


def _walk(graph, start, rng, target):
    chain = [start]; visited = {start}; dist = 0.0
    for _ in range(900):
        here = chain[-1]
        opts = [p for p in graph[here] if p not in visited]
        # No crossing back near the route already driven (keeps it a clean sprint).
        opts = [p for p in opts if all(math.dist(p, q) > 25 for q in chain[:-6:3])]
        if not opts:
            break
        if len(chain) > 1:
            prev = chain[-2]
            hx, hz = here[0] - prev[0], here[1] - prev[1]; hl = math.hypot(hx, hz) or 1
            def score(p):
                px, pz = p[0] - here[0], p[1] - here[1]; pl = math.hypot(px, pz) or 1
                straight = (hx * px + hz * pz) / (hl * pl)
                return straight * 1.2 + graph[here][p] * .05 + rng.random() * .9
            nxt = max(opts, key=score)
        else:
            nxt = max(opts, key=lambda p: graph[here][p] + rng.random())
        dist += math.dist(here, nxt); chain.append(nxt); visited.add(nxt)
        if dist >= target:
            break
    return chain, dist


def generate(folder, towns, avoid, count_per_town, seed=7):
    """towns: [(name, east, north)]; avoid: start points already used."""
    routes = []
    for name, east, north in towns:
        graph = road_graph(folder, east, north)
        nodes = [p for p in graph if math.dist(p, (east, north)) < 2200 and len(graph[p]) >= 2]
        if len(nodes) < 20:
            continue
        rng = random.Random(f'{seed}:{name}')
        made = []
        for attempt in range(400):
            if len(made) >= count_per_town:
                break
            start = rng.choice(nodes)
            if any(math.dist(start, a) < 900 for a in avoid + [r[0] for r in made]):
                continue
            target = rng.uniform(2600, 4600)
            chain, dist = _walk(graph, start, rng, target)
            if dist < 2300 or math.dist(chain[0], chain[-1]) < 1100:
                continue
            made.append(chain)
        for chain in made:
            routes.append({'town': name, 'points': [list(p) for p in chain]})
            avoid.append(chain[0])
    return routes


def nearest_road(folder, east, north, max_distance=150):
    """Closest point on a drivable road (any width) and the road direction there."""
    cx, cz = math.floor(east / CHUNK), math.floor(north / CHUNK)
    best = None
    for dx in (-1, 0, 1):
        for dz in (-1, 0, 1):
            f = folder / f'{cx + dx}_{cz + dz}.rup'
            if not f.exists():
                continue
            b = zlib.decompress(f.read_bytes()[4:])
            n = struct.unpack_from('<I', b, 4)[0]
            off = 16 + 65 * 65 * 2
            for ax, az, bx, bz, meta in struct.iter_unpack('<HHHHI', b[off:off + n * 12]):
                kind = meta & 255; flags = meta >> 24; width = ((meta >> 8) & 255) * .1
                if (ax, az) == (bx, bz) or flags & 5 or kind < 2 or kind > 7 or width < 3.5:
                    continue
                a = ((cx + dx) * CHUNK + ax / 4, (cz + dz) * CHUNK + az / 4)
                q = ((cx + dx) * CHUNK + bx / 4, (cz + dz) * CHUNK + bz / 4)
                vx, vz = q[0] - a[0], q[1] - a[1]; l2 = vx * vx + vz * vz
                t = max(0., min(1., ((east - a[0]) * vx + (north - a[1]) * vz) / l2))
                p = (a[0] + vx * t, a[1] + vz * t)
                d = math.dist(p, (east, north))
                if d <= max_distance and (best is None or d < best[0]):
                    l = math.sqrt(l2); best = (d, p, (vx / l, vz / l))
    return best

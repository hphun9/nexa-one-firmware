"""Build HCM099.BIN offline from a Vietnam OSM PBF. Requires osmium and shapely."""

import argparse
import itertools
import math
import struct
import unicodedata
import zlib
from collections import Counter
from pathlib import Path

SIDE = 2048
RELATION = 1973756
CREDIT = b"OpenStreetMap contributors, ODbL https://openstreetmap.org/copyright"


def label(text):
    text = unicodedata.normalize("NFC", " ".join(text.split()))
    return text.encode()[:47].decode(errors="ignore").strip()


def direction(tags):
    if tags.get("oneway:conditional"):
        return 0
    implied = tags.get("junction") == "roundabout" or tags.get("highway") == "motorway"
    value = tags.get("oneway", "yes" if implied else "no")
    return {"yes": 1, "true": 1, "1": 1, "-1": -1}.get(value, 0)


def project(lon, lat):
    span = 1 << 26
    return (
        round(span * (lon + 180) / 360),
        round(span * (1 - math.asinh(math.tan(math.radians(lat))) / math.pi) / 2),
    )


def add(cells, level, flow, name, pts):
    # A boundary segment belongs to both cells. Preserve every bend, reversing
    # the geometry for a reverse one-way before computing any arrow position.
    if flow < 0:
        pts = pts[::-1]
    flags = level | (128 if flow else 0)
    last = {}
    for a, b in itertools.pairwise(pts):
        if a == b:
            continue
        if max(abs(a[0] - b[0]), abs(a[1] - b[1])) > SIDE:
            mid = ((a[0] + b[0]) // 2, (a[1] + b[1]) // 2)
            add(cells, level, abs(flow), name, [a, mid, b])
            last = {}
            continue
        for x in range(min(a[0], b[0]) // SIDE, max(a[0], b[0]) // SIDE + 1):
            for y in range(min(a[1], b[1]) // SIDE, max(a[1], b[1]) // SIDE + 1):
                k = x, y
                if k not in last or last[k][-1] != a or len(last[k]) >= 128:
                    last[k] = [a]
                    cells.setdefault(k, []).append((flags, name, last[k]))
                last[k].append(b)


def boundary(path, osm, geo):
    from osmium.filter import IdFilter

    ids = set()
    for rel in osm.FileProcessor(path, osm.osm.RELATION).with_filter(
        IdFilter([RELATION])
    ):
        if any(m.role == "inner" for m in rel.members):
            raise ValueError("unsupported boundary")
        ids = {m.ref for m in rel.members if m.role == "outer" and m.type == "w"}
    lines = [
        [n.ref for n in w.nodes]
        for w in osm.FileProcessor(path, osm.osm.WAY).with_filter(IdFilter(list(ids)))
    ]
    nodes = {i for line in lines for i in line}
    pos = {
        n.id: (n.location.lon, n.location.lat)
        for n in osm.FileProcessor(path, osm.osm.NODE).with_filter(
            IdFilter(list(nodes))
        )
    }
    assert len(lines) == len(ids) and len(nodes) == len(pos)
    poly = geo.polygonize([geo.LineString([pos[i] for i in line]) for line in lines])
    assert geo.intersects_xy(poly, 106.698, 10.7725)
    return poly.buffer(0.003)


def extract(path):
    import osmium as osm
    import shapely as geo

    poly = boundary(path, osm, geo)
    geo.prepare(poly)

    def inside(x, y):
        return 105.9 < x < 108.5 and 8.3 < y < 11.6 and geo.intersects_xy(poly, x, y)

    levels = {}
    for i, group in enumerate(
        [
            "footway steps path pedestrian cycleway living_street_path",
            "service track",
            "residential living_street unclassified road",
            "tertiary tertiary_link",
            "secondary secondary_link",
            "trunk primary primary_link trunk_link motorway motorway_link",
        ],
        1,
    ):
        levels.update(dict.fromkeys(group.split(), i))
    cells = {}
    stats = Counter()
    places = {}
    streets = {}

    def poi(tags, x, y, name):
        if not name or len(name) < 2:
            return
        first = (
            tags.get("amenity")
            in ("marketplace", "hospital", "university", "bus_station")
            or tags.get("tourism") in ("attraction", "museum", "viewpoint")
            or tags.get("historic")
            or tags.get("railway") == "station"
            or tags.get("aeroway") == "aerodrome"
            or tags.get("shop") == "mall"
            or tags.get("leisure") == "park"
            or tags.get("place") in ("town", "city", "suburb")
        )
        if (
            first
            or tags.get("amenity")
            in (
                "school",
                "college",
                "townhall",
                "library",
                "place_of_worship",
                "fuel",
                "clinic",
                "theatre",
                "cinema",
                "police",
                "post_office",
                "ferry_terminal",
            )
            or tags.get("office") == "government"
            or tags.get("place") in ("village", "quarter", "neighbourhood")
            or tags.get("shop") == "supermarket"
            or tags.get("leisure") == "stadium"
        ):
            px, py = project(x, y)
            places.setdefault(
                (name, px // 300, py // 300), (0 if first else 1, name, px, py)
            )

    nodes = osm.FileProcessor(path, osm.osm.NODE).with_filter(
        osm.filter.KeyFilter("name", "name:vi")
    )
    for n in nodes:
        if not n.location.valid():
            continue
        x, y = n.location.lon, n.location.lat
        if inside(x, y):
            poi(n.tags, x, y, label(n.tags.get("name:vi") or n.tags.get("name", "")))
    ways = (
        osm.FileProcessor(path, osm.osm.NODE | osm.osm.WAY)
        .with_locations("sparse_mem_array")
        .with_filter(osm.filter.EntityFilter(osm.osm.WAY))
        .with_filter(osm.filter.KeyFilter("highway", "name", "name:vi", "waterway"))
    )
    for w in ways:
        if len(w.nodes) < 2 or not w.nodes[0].location.valid():
            continue
        a = w.nodes[0].location
        if not inside(a.lon, a.lat) and (
            not w.nodes[-1].location.valid()
            or not inside(w.nodes[-1].lon, w.nodes[-1].lat)
        ):
            continue
        t = w.tags
        typ = t.get("highway")
        name = label(t.get("name:vi") or t.get("name", ""))
        if not all(n.location.valid() for n in w.nodes):
            continue
        pts = [(n.lon, n.lat) for n in w.nodes]
        x, y = pts[len(pts) // 2]
        if typ in levels and t.get("area") != "yes":
            name = label(name.removeprefix("Đường ") or t.get("ref", ""))
            flow = direction(t) if levels[typ] > 1 else 0
            geom = [project(*p) for p in pts]
            add(cells, levels[typ], flow, name, geom)
            stats["ways"] += 1
            if flow:
                stats["oneway"] += 1
            if name and levels[typ] >= 2:
                px, py = geom[len(geom) // 2]
                streets.setdefault((name, px // 16000, py // 16000), (2, name, px, py))
        elif t.get("waterway") in ("river", "canal", "stream"):
            add(cells, 0, 0, name, [project(*p) for p in pts])
        elif name:
            if pts[0] == pts[-1]:
                x, y = (sum(v) / len(v) for v in zip(*pts[:-1]))
            poi(t, x, y, name)
    for priority, name, x, y in places.values():
        cells.setdefault((x // SIDE, y // SIDE), []).append(
            (7 + priority, name, [(x, y)])
        )
    stats.update(places=len(places), street_entries=len(streets), cells=len(cells))
    print(dict(stats), flush=True)
    return cells, sorted([*places.values(), *streets.values()])


def pack(cells, places):
    table = bytearray()
    data = bytearray()
    largest = 0
    for (x, y), features in sorted(cells.items()):
        block = bytearray()
        for flags, name, pts in sorted(features, key=lambda f: f[0] & 127):
            title = name.encode()
            block.extend(bytes((flags, len(pts), len(title))) + title)
            for a, b in pts:
                block.extend(struct.pack("<hh", a - x * SIDE, b - y * SIDE))
        table.extend(
            struct.pack("<HHIII", x, y, len(data), len(block), zlib.crc32(block))
        )
        largest = max(largest, len(block))
        data += block
    directory = bytearray()
    for rank, name, x, y in places:
        title = name.encode()
        directory.extend(struct.pack("<IIBB", x, y, rank, len(title)) + title)
    print(
        "index/search/max block/geometry",
        len(table),
        len(directory),
        largest,
        len(data),
        flush=True,
    )
    header = struct.pack(
        "<8s6I",
        b"NXCITY01",
        len(table),
        len(directory),
        len(data),
        zlib.crc32(table),
        zlib.crc32(directory),
        largest,
    )
    return header + CREDIT.ljust(96, b"\0") + table + directory + data


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("pbf")
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    result = pack(*extract(args.pbf))
    with args.output.open("xb") as f:
        f.write(result)
    print("bytes", len(result))

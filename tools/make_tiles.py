"""Build offline topo map tiles for the Dragon Radar.

Downloads Copernicus GLO-30 elevation data (or uses your own GeoTIFF) and
OpenStreetMap roads, then renders tiles in the format the firmware reads:

    <out>/map/meta.txt
    <out>/map/{z}/{x}/{y}.bin     256 x 256 bytes, row by row

Each byte (format=2): bits 7-5 hillshade (0 dark .. 7 bright), bit 3 no-data,
bits 4+2 road class (0 none, 1 minor, 2 medium, 3 major),
bits 1-0 contour class (0 none, 1 minor, 2 major, 3 index).
Road data (c) OpenStreetMap contributors, ODbL.

Copy the whole `map` folder to the root of the SD card.

Example (Doi Inthanon area):
    python make_tiles.py --bbox 98.40 18.45 98.60 18.65 --zooms 12-15 --name "Doi Inthanon" --out sd_card
"""
import argparse
import json
import math
import os
import re
import sys
from collections import defaultdict
import time
import urllib.error
import urllib.parse
import urllib.request

import numpy as np
import rasterio
from rasterio.merge import merge
from rasterio.transform import from_bounds
from rasterio.warp import Resampling, reproject

TILE = 256
PAD = 4                      # extra pixels around each tile for gradients/contours
MERC_HALF = 20037508.342789244
NODATA_PX = 0x08
DEM_NODATA = -32767.0
COP_URL = "https://copernicus-dem-30m.s3.amazonaws.com/{name}/{name}.tif"
OVERPASS_URLS = [
    "https://overpass-api.de/api/interpreter",
    "https://overpass.kumi.systems/api/interpreter",
]
FORMAT = 2

# highway tag -> (road class, line width in px at zoom 11, 12, 13, 14, 15; 0 = hidden)
ROADS = {
    "motorway": (3, (2, 2, 3, 4, 5)), "trunk": (3, (2, 2, 3, 4, 5)), "primary": (3, (1, 2, 2, 3, 4)),
    "motorway_link": (3, (0, 1, 1, 2, 3)), "trunk_link": (3, (0, 1, 1, 2, 3)), "primary_link": (3, (0, 1, 1, 2, 3)),
    "secondary": (2, (1, 1, 2, 3, 3)), "tertiary": (2, (0, 1, 1, 2, 3)),
    "secondary_link": (2, (0, 1, 1, 2, 2)), "tertiary_link": (2, (0, 1, 1, 2, 2)),
    "unclassified": (1, (0, 1, 1, 1, 2)), "residential": (1, (0, 0, 1, 1, 2)), "living_street": (1, (0, 0, 1, 1, 2)),
    "service": (1, (0, 0, 0, 1, 1)), "track": (1, (0, 0, 0, 1, 1)),
}


# ---------------------------------------------------------------- tiles math
def lonlat_to_tile(lon, lat, z):
    n = 2 ** z
    s = math.sin(math.radians(max(min(lat, 85.0511), -85.0511)))
    x = (lon + 180.0) / 360.0 * n
    y = (0.5 - math.log((1 + s) / (1 - s)) / (4 * math.pi)) * n
    return x, y


def tile_lat(y, z):
    n = math.pi - 2 * math.pi * y / 2 ** z
    return math.degrees(math.atan(math.sinh(n)))


def tile_range(bbox, z):
    lon0, lat0, lon1, lat1 = bbox
    x0, y0 = lonlat_to_tile(lon0, lat1, z)
    x1, y1 = lonlat_to_tile(lon1, lat0, z)
    return range(int(x0), int(x1) + 1), range(int(y0), int(y1) + 1)


def tile_bounds_3857(x, y, z):
    size = 2 * MERC_HALF / 2 ** z
    minx = -MERC_HALF + x * size
    maxy = MERC_HALF - y * size
    return minx, maxy - size, minx + size, maxy


def intervals_for(z, max_zoom, base):
    minor = base * 2 ** max(0, max_zoom - z)
    return minor, minor * 5, minor * 10


# ---------------------------------------------------------------- DEM
def cop_name(lat, lon):
    ns = "N" if lat >= 0 else "S"
    ew = "E" if lon >= 0 else "W"
    return f"Copernicus_DSM_COG_10_{ns}{abs(lat):02d}_00_{ew}{abs(lon):03d}_00_DEM"


def download_dem(bbox, cache_dir):
    os.makedirs(cache_dir, exist_ok=True)
    lon0, lat0, lon1, lat1 = bbox
    paths = []
    for lat in range(math.floor(lat0), math.ceil(lat1)):
        for lon in range(math.floor(lon0), math.ceil(lon1)):
            name = cop_name(lat, lon)
            path = os.path.join(cache_dir, name + ".tif")
            if os.path.exists(path + ".none"):   # remembered as sea, don't ask the server again
                continue
            if not os.path.exists(path):
                url = COP_URL.format(name=name)
                print(f"download {url}")
                try:
                    urllib.request.urlretrieve(url, path + ".part")
                except urllib.error.HTTPError as e:
                    if e.code in (403, 404):
                        print("  no tile here (sea), skipped")
                        open(path + ".none", "w").close()
                        continue
                    raise
                os.replace(path + ".part", path)
            paths.append(path)
    if not paths:
        sys.exit("No elevation data found for this area")
    return paths


def dem_paths_for(paths, bounds):
    """Copernicus 1x1 degree files that touch bounds (your own --dem file is always used)."""
    lon0, lat0, lon1, lat1 = bounds
    out = []
    for p in paths:
        m = re.search(r"_([NS])(\d+)_00_([EW])(\d+)_00_DEM", os.path.basename(p))
        if not m:
            out.append(p)
            continue
        lat = int(m.group(2)) * (1 if m.group(1) == "N" else -1)
        lon = int(m.group(4)) * (1 if m.group(3) == "E" else -1)
        if lat < lat1 and lat + 1 > lat0 and lon < lon1 and lon + 1 > lon0:
            out.append(p)
    return out


def load_dem(paths, bbox, margin=0.02):
    lon0, lat0, lon1, lat1 = bbox
    srcs = [rasterio.open(p) for p in paths]
    try:
        arr, transform = merge(
            srcs,
            bounds=(lon0 - margin, lat0 - margin, lon1 + margin, lat1 + margin),
            nodata=DEM_NODATA,
        )
        crs = srcs[0].crs
    finally:
        for s in srcs:
            s.close()
    return arr[0].astype(np.float32), transform, crs


# ---------------------------------------------------------------- roads
def download_roads(bbox, cache_dir, step=0.25):
    """Fetch OSM roads in step x step degree chunks (cached), return a list of (class, widths, lon, lat)."""
    os.makedirs(cache_dir, exist_ok=True)
    lon0, lat0, lon1, lat1 = bbox
    tags = "|".join(ROADS)
    ways = {}
    lat = math.floor(lat0 / step) * step
    while lat < lat1:
        lon = math.floor(lon0 / step) * step
        while lon < lon1:
            path = os.path.join(cache_dir, f"roads_{lat:.2f}_{lon:.2f}.json")
            if not os.path.exists(path):
                q = (f'[out:json][timeout:180];way[highway~"^({tags})$"]'
                     f'({lat:.4f},{lon:.4f},{lat + step:.4f},{lon + step:.4f});out geom;')
                for attempt in range(4 * len(OVERPASS_URLS)):
                    url = OVERPASS_URLS[attempt % len(OVERPASS_URLS)]   # busy server -> try the next mirror
                    try:
                        print(f"download roads {lat:.2f},{lon:.2f} from {urllib.parse.urlparse(url).netloc}")
                        req = urllib.request.Request(url, data=urllib.parse.urlencode({"data": q}).encode(),
                                                     headers={"User-Agent": "dragon-radar-make-tiles"})
                        data = urllib.request.urlopen(req, timeout=240).read()
                        json.loads(data)
                        break
                    except (urllib.error.URLError, TimeoutError, ValueError) as e:
                        print(f"  retry ({e})")
                        time.sleep(30)
                else:
                    sys.exit("Overpass download failed, run again later (finished chunks are cached)")
                with open(path + ".part", "wb") as f:
                    f.write(data)
                os.replace(path + ".part", path)
                time.sleep(2)
            with open(path, encoding="utf-8") as f:
                elements = json.load(f)["elements"]
            for w in elements:
                spec = ROADS.get(w.get("tags", {}).get("highway"))
                if spec and "geometry" in w and w["id"] not in ways:
                    g = w["geometry"]
                    ways[w["id"]] = (spec[0], spec[1], np.array([p["lon"] for p in g]), np.array([p["lat"] for p in g]))
            lon += step
        lat += step
    roads = sorted(ways.values(), key=lambda r: r[0])   # minor first so major roads are drawn on top
    print(f"{len(roads)} roads")
    return roads


def load_roads_pbf(path, bbox):
    """Read roads from an OpenStreetMap .pbf extract (e.g. Geofabrik), better than Overpass for whole countries."""
    import osmium

    lon0, lat0, lon1, lat1 = bbox
    roads = []
    fp = osmium.FileProcessor(path).with_locations().with_filter(osmium.filter.KeyFilter("highway"))
    for obj in fp:
        if not obj.is_way():
            continue
        spec = ROADS.get(obj.tags.get("highway"))
        if not spec:
            continue
        try:
            pts = [(n.lon, n.lat) for n in obj.nodes]
        except osmium.InvalidLocationError:
            continue
        if len(pts) < 2:
            continue
        a = np.array(pts, np.float64)
        if a[:, 0].max() < lon0 or a[:, 0].min() > lon1 or a[:, 1].max() < lat0 or a[:, 1].min() > lat1:
            continue
        roads.append((spec[0], spec[1], a[:, 0], a[:, 1]))
    roads.sort(key=lambda r: r[0])   # minor first so major roads are drawn on top
    print(f"{len(roads)} roads from {os.path.basename(path)}")
    return roads


class RoadIndex:
    CELL = 0.1   # degrees per grid cell of the spatial index

    def __init__(self, roads):
        self.roads = roads
        self.grid = defaultdict(list)
        for i, r in enumerate(roads):
            for cy in range(int(math.floor(r[3].min() / self.CELL)), int(math.floor(r[3].max() / self.CELL)) + 1):
                for cx in range(int(math.floor(r[2].min() / self.CELL)), int(math.floor(r[2].max() / self.CELL)) + 1):
                    self.grid[(cx, cy)].append(i)

    def raster(self, x, y, z):
        """Road class per pixel (0-3) for one tile."""
        from PIL import Image, ImageDraw

        zi = min(max(z - 11, 0), 4)
        n = 2 ** z
        lon_a = x / n * 360 - 180
        lon_b = (x + 1) / n * 360 - 180
        lat_a, lat_b = tile_lat(y + 1, z), tile_lat(y, z)
        mlon = (lon_b - lon_a) * 0.05
        mlat = (lat_b - lat_a) * 0.05
        hit = set()
        for cy in range(int(math.floor((lat_a - mlat) / self.CELL)), int(math.floor((lat_b + mlat) / self.CELL)) + 1):
            for cx in range(int(math.floor((lon_a - mlon) / self.CELL)), int(math.floor((lon_b + mlon) / self.CELL)) + 1):
                hit.update(self.grid.get((cx, cy), ()))
        hit = sorted(hit)   # index order = class order, so higher classes overwrite
        if len(hit) == 0:
            return np.zeros((TILE, TILE), np.uint8)
        img = Image.new("L", (TILE, TILE), 0)
        d = ImageDraw.Draw(img)
        scale = n * TILE
        for i in hit:   # roads are sorted by class, so higher classes overwrite
            cls, widths, lon, lat = self.roads[i]
            w = widths[zi]
            if not w:
                continue
            s = np.sin(np.radians(lat))
            px = (lon + 180) / 360 * scale - x * TILE
            py = (0.5 - np.log((1 + s) / (1 - s)) / (4 * math.pi)) * scale - y * TILE
            d.line(list(zip(px.tolist(), py.tolist())), fill=cls, width=w, joint="curve" if w > 2 else None)
        return np.array(img, np.uint8)


# ---------------------------------------------------------------- rendering
def hillshade(elev, cell, azimuth=315.0, altitude=45.0, zfactor=1.5):
    dzdy, dzdx = np.gradient(elev * zfactor, cell)   # dzdy: towards south (row +)
    slope = np.arctan(np.hypot(dzdx, dzdy))
    aspect = np.arctan2(dzdy, -dzdx)
    zen = math.radians(90.0 - altitude)
    az = math.radians((360.0 - azimuth + 90.0) % 360.0)
    hs = math.cos(zen) * np.cos(slope) + math.sin(zen) * np.sin(slope) * np.cos(az - aspect)
    return np.clip(hs, 0, 1)


def contour_classes(e, minor, major, index):
    """Raster contours: a pixel is on a line where a contour level lies between it and its neighbour."""
    cls = np.zeros(e.shape, np.uint8)
    pairs = [
        ((slice(None), slice(None, -1)), (slice(None), slice(1, None))),   # right neighbour
        ((slice(None, -1), slice(None)), (slice(1, None), slice(None))),   # lower neighbour
    ]
    with np.errstate(invalid="ignore"):
        for sa, sb in pairs:
            a, b = e[sa], e[sb]
            valid = ~(np.isnan(a) | np.isnan(b))
            target = cls[sa]
            for step, val in ((minor, 1), (major, 2), (index, 3)):
                hit = valid & (np.floor(a / step) != np.floor(b / step))
                np.maximum(target, np.where(hit, val, 0).astype(np.uint8), out=target)

    # major/index lines 2 px thick
    thick = np.where(cls >= 2, cls, 0).astype(np.uint8)
    np.maximum(cls[1:, :], thick[:-1, :], out=cls[1:, :])
    np.maximum(cls[:, 1:], thick[:, :-1], out=cls[:, 1:])
    return cls


def box_blur(a):
    p = np.pad(a, 1, mode="edge")
    return sum(p[dy:dy + a.shape[0], dx:dx + a.shape[1]] for dy in range(3) for dx in range(3)) / 9.0


def render_tile(dem, x, y, z, intervals, zfactor, roads=None):
    arr, transform, crs = dem
    minx, miny, maxx, maxy = tile_bounds_3857(x, y, z)
    res = (maxx - minx) / TILE
    size = TILE + 2 * PAD
    dst_transform = from_bounds(minx - PAD * res, miny - PAD * res, maxx + PAD * res, maxy + PAD * res, size, size)
    elev = np.full((size, size), np.nan, np.float32)
    reproject(
        source=arr, destination=elev,
        src_transform=transform, src_crs=crs, src_nodata=DEM_NODATA,
        dst_transform=dst_transform, dst_crs="EPSG:3857", dst_nodata=np.nan,
        resampling=Resampling.cubic,
    )
    if np.all(np.isnan(elev)):
        return None

    lat = tile_lat(y + 0.5, z)
    ground = res * math.cos(math.radians(lat))   # metres per pixel on the ground
    nodata = np.isnan(elev)
    filled = np.where(nodata, np.nanmean(elev), elev)

    # 4x4 ordered dither hides banding from the 8 shade levels
    bayer = np.array([[0, 8, 2, 10], [12, 4, 14, 6], [3, 11, 1, 9], [15, 7, 13, 5]]) / 16.0
    dither = np.tile(bayer, (size // 4 + 1, size // 4 + 1))[:size, :size]
    shade = np.clip(np.floor(hillshade(filled, ground, zfactor=zfactor) * 7 + dither), 0, 7).astype(np.uint8)
    smooth = box_blur(filled)
    smooth[nodata] = np.nan
    cls = contour_classes(smooth, *intervals)

    px = (shade << 5) | cls
    px[nodata] = NODATA_PX
    px = px[PAD:PAD + TILE, PAD:PAD + TILE].astype(np.uint8)
    if roads is not None:
        road = roads.raster(x, y, z)
        px |= ((road >> 1) << 4) | ((road & 1) << 2)
    return px


# ---------------------------------------------------------------- preview
def palette(mode):
    pal = np.zeros(256, np.uint8)
    for v in range(256):
        shade, cls = (v >> 5) * 15 // 7, v & 3
        road = ((v >> 4) & 1) << 1 | ((v >> 2) & 1)
        if mode == "road" and road:
            c = (0, 95, 175, 255)[road]
        elif v & NODATA_PX:
            c = 40
        elif mode == "road":
            c = (v >> 5) * 5
        elif mode == "topo":
            c = (0, 130, 60, 0)[cls] if cls else 250 - (15 - shade) * 2
        elif mode == "hillshade":
            c = shade * 17 * (6 if cls == 3 else 10) // 10
        else:
            c = 0 if cls == 3 else 120 if cls == 2 else 250
        pal[v] = c
    return pal


def write_previews(out_map, bbox, z):
    from PIL import Image

    lon = (bbox[0] + bbox[2]) / 2
    lat = (bbox[1] + bbox[3]) / 2
    cx, cy = (int(v) for v in lonlat_to_tile(lon, lat, z))
    mosaic = np.full((TILE * 3, TILE * 3), NODATA_PX, np.uint8)
    for dy in range(3):
        for dx in range(3):
            path = os.path.join(out_map, str(z), str(cx + dx - 1), f"{cy + dy - 1}.bin")
            if os.path.exists(path):
                tile = np.fromfile(path, np.uint8).reshape(TILE, TILE)
                mosaic[dy * TILE:(dy + 1) * TILE, dx * TILE:(dx + 1) * TILE] = tile
    for mode in ("topo", "hillshade", "contour", "road"):
        path = os.path.join(os.path.dirname(out_map), f"preview_{mode}.png")
        Image.fromarray(palette(mode)[mosaic]).save(path)
        print(f"preview: {path}")


# ---------------------------------------------------------------- main
def parse_zooms(text):
    if "-" in text:
        a, b = text.split("-")
        return list(range(int(a), int(b) + 1))
    return [int(text)]


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--bbox", nargs=4, type=float, required=True, metavar=("MIN_LON", "MIN_LAT", "MAX_LON", "MAX_LAT"))
    ap.add_argument("--zooms", default="12-15", help="zoom levels, e.g. 12-15")
    ap.add_argument("--name", default="Offline map", help="map name shown on the device")
    ap.add_argument("--out", default="sd_card", help="output folder (copy its 'map' folder to the SD card)")
    ap.add_argument("--dem", help="your own DEM GeoTIFF (default: download Copernicus GLO-30)")
    ap.add_argument("--cache", default="dem_cache", help="where downloaded DEM files are kept")
    ap.add_argument("--road-cache", default="osm_cache", help="where downloaded OpenStreetMap roads are kept")
    ap.add_argument("--no-roads", action="store_true", help="skip OpenStreetMap roads")
    ap.add_argument("--roads-pbf", help="read roads from an OSM .pbf extract instead of Overpass "
                                        "(e.g. https://download.geofabrik.de/asia/thailand-latest.osm.pbf)")
    ap.add_argument("--resume", action="store_true", help="skip tiles that already exist (continue a stopped run)")
    ap.add_argument("--interval", type=float, default=10.0, help="minor contour interval at max zoom (m)")
    ap.add_argument("--zfactor", type=float, default=1.5, help="hillshade vertical exaggeration")
    ap.add_argument("--dry-run", action="store_true", help="only print tile count and size")
    ap.add_argument("--no-preview", action="store_true", help="skip preview PNGs")
    args = ap.parse_args()

    bbox = args.bbox
    if bbox[0] >= bbox[2] or bbox[1] >= bbox[3]:
        sys.exit("bbox must be MIN_LON MIN_LAT MAX_LON MAX_LAT")
    zooms = parse_zooms(args.zooms)
    max_zoom = max(zooms)

    total = 0
    for z in zooms:
        xs, ys = tile_range(bbox, z)
        n = len(xs) * len(ys)
        total += n
        minor, major, index = intervals_for(z, max_zoom, args.interval)
        print(f"z{z}: {n} tiles, contours {minor:g}/{major:g}/{index:g} m")
    print(f"total {total} tiles, about {total * TILE * TILE / 1e6:.0f} MB on the SD card")
    if args.dry_run:
        return

    paths = [args.dem] if args.dem else download_dem(bbox, args.cache)
    if args.no_roads:
        roads = None
    elif args.roads_pbf:
        roads = RoadIndex(load_roads_pbf(args.roads_pbf, bbox))
    else:
        roads = RoadIndex(download_roads(bbox, args.road_cache))

    # Work in 1x1 degree blocks so a whole country never has to fit in RAM at once.
    # Each tile goes to the block holding its centre; the block's DEM covers all its tiles.
    blocks = defaultdict(list)
    for z in zooms:
        xs, ys = tile_range(bbox, z)
        for x in xs:
            lon = (x + 0.5) / 2 ** z * 360 - 180
            for y in ys:
                blocks[(math.floor(lon), math.floor(tile_lat(y + 0.5, z)))].append((z, x, y))

    out_map = os.path.join(args.out, "map")
    done = written = 0
    t0 = time.time()
    for bi, key in enumerate(sorted(blocks)):
        tiles = blocks[key]
        bounds = [180.0, 90.0, -180.0, -90.0]
        for z, x, y in tiles:
            n = 2 ** z
            bounds[0] = min(bounds[0], x / n * 360 - 180)
            bounds[2] = max(bounds[2], (x + 1) / n * 360 - 180)
            bounds[1] = min(bounds[1], tile_lat(y + 1, z))
            bounds[3] = max(bounds[3], tile_lat(y, z))
        block_paths = dem_paths_for(paths, bounds)
        if args.resume:
            tiles = [t for t in tiles if not os.path.exists(os.path.join(out_map, str(t[0]), str(t[1]), f"{t[2]}.bin"))]
        if not block_paths or not tiles:   # open sea, or already built
            done += len(blocks[key])
            continue
        dem = load_dem(block_paths, bounds)
        done += len(blocks[key]) - len(tiles)
        for z, x, y in tiles:
            tile = render_tile(dem, x, y, z, intervals_for(z, max_zoom, args.interval), args.zfactor, roads)
            done += 1
            if tile is not None:
                d = os.path.join(out_map, str(z), str(x))
                os.makedirs(d, exist_ok=True)
                tile.tofile(os.path.join(d, f"{y}.bin"))
                written += 1
            if done % 50 == 0 or done == total:
                el = time.time() - t0
                print(f"\rblock {bi + 1}/{len(blocks)}  {done}/{total} tiles ({el:.0f} s)", end="", flush=True)
        del dem
    print()

    os.makedirs(out_map, exist_ok=True)
    with open(os.path.join(out_map, "meta.txt"), "w", encoding="ascii", errors="replace") as f:
        f.write(f"name={args.name}\n")
        f.write(f"format={FORMAT}\n")
        f.write(f"minzoom={min(zooms)}\n")
        f.write(f"maxzoom={max_zoom}\n")
        f.write("bbox={:.5f},{:.5f},{:.5f},{:.5f}\n".format(*bbox))
    print(f"wrote {written} tiles to {out_map}")

    if not args.no_preview:
        write_previews(out_map, bbox, max_zoom)


if __name__ == "__main__":
    main()

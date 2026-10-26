#!/usr/bin/env python3
"""Downloads the CC0 Poly Haven models, textures and HDRI the ad's cold open is built from (Tools/Ad/build_scene.py)
into Tools/Ad/_assets (git-ignored). Re-running skips what is already there.

    python Tools/Ad/fetch_ad_assets.py
"""
import json, os, urllib.request

OUT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "_assets")
MODELS = ["ArmChair_01", "side_table_tall_01", "wooden_bookshelf_worn", "mantel_clock_01", "brass_candleholders",
          "fancy_picture_frame_01", "vintage_oil_lamp", "wooden_bowl_01", "decorative_book_set_01", "wooden_candlestick"]
TEXTURES = {"red_brick_03": "2k", "herringbone_parquet": "2k", "painted_plaster_wall": "1k", "bark_willow": "1k",
            "wood_planks_dirt": "1k", "cobblestone_floor_08": "1k", "fabric_pattern_07": "1k", "dark_wood": "1k"}
HDRI = ("cobblestone_street_night", "2k")
UA = {"User-Agent": "PuzzleMagic-ad-builder"}


def get(url, dst):
    if os.path.exists(dst) and os.path.getsize(dst) > 0:
        return
    os.makedirs(os.path.dirname(dst), exist_ok=True)
    with urllib.request.urlopen(urllib.request.Request(url, headers=UA)) as r, open(dst + ".part", "wb") as f:
        f.write(r.read())
    os.replace(dst + ".part", dst)


def files(asset):
    with urllib.request.urlopen(urllib.request.Request("https://api.polyhaven.com/files/" + asset, headers=UA)) as r:
        return json.load(r)


def main():
    for m in MODELS:
        g = files(m)["gltf"]["1k"]["gltf"]
        base = os.path.join(OUT, "models", m)
        get(g["url"], os.path.join(base, os.path.basename(g["url"])))
        for rel, inc in g.get("include", {}).items():
            get(inc["url"], os.path.join(base, rel))
        print("model", m)
    for t, res in TEXTURES.items():
        f = files(t)
        for kind in ("Diffuse", "nor_gl", "Rough", "Displacement", "AO"):
            if kind in f and res in f[kind]:
                url = f[kind][res]["jpg"]["url"] if "jpg" in f[kind][res] else f[kind][res]["png"]["url"]
                get(url, os.path.join(OUT, "textures", t, kind + os.path.splitext(url)[1]))
        print("texture", t)
    h = files(HDRI[0])["hdri"][HDRI[1]]["hdr"]["url"]
    get(h, os.path.join(OUT, "hdri", HDRI[0] + ".hdr"))
    print("hdri", HDRI[0])


if __name__ == "__main__":
    main()

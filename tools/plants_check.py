#!/usr/bin/env python3
"""Check the plant catalogue's candidate lists (flora/plants, design/plants.md)
in design/plants/regions/. Errors are schema violations or broken references;
warnings are things worth a look (a lookalike in a region not drafted yet).
Full records in design/plants/catalog/ are checked against the candidates
(schema, bands, two-way lookalikes with matching danger, tree-id hosts,
fossil periods). Exits 1 if there are errors. Needs PyYAML.

usage:
  plants_check.py                 check candidates and every catalog file
  plants_check.py FILE...         check candidates and only these catalog files
  plants_check.py --header FILE   print the summary header for one list
"""
import collections
import glob
import os
import re
import sys

import yaml

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..")
PLANTS = os.path.join(ROOT, "design", "plants")
TREES = os.path.join(ROOT, "design", "trees", "regions")
FUNGI = os.path.join(ROOT, "design", "fungi", "regions")

RANK = {"species", "genus", "group"}
STATUS = {"extant", "extinct-in-wild", "extinct"}
TIER = {1, 2, 3}
INCLUSION = ["well-known", "folklore", "cultural", "striking", "flowers", "edible",
             "poisonous", "psychoactive", "medicinal", "product", "ecological", "lookalike",
             "prehistoric"]
GROUP = ["shrub", "graminoid", "forb", "fern", "moss"]
REGIONS = {"cosmopolitan", "europe-mediterranean", "north-america", "central-south-america",
           "sub-saharan-africa", "middle-east-central-asia", "south-southeast-asia",
           "east-asia", "oceania", "prehistoric"}
CANDIDATE_KEYS = ["id", "names", "scientific", "rank", "stands_for", "distinct_from",
                  "lookalikes", "split_from", "tier", "status", "inclusion", "group", "region",
                  "why"]
TEMPERATURE = ["cold", "cool-temperate", "warm-temperate", "subtropical", "tropical"]
MOISTURE = ["arid", "semi-arid", "seasonally-dry", "subhumid", "humid", "wet"]
STRATA = {"emergent", "canopy", "understory", "shrub", "herbaceous", "floor", "open", "aquatic"}
SHADE = {"tolerant", "intermediate", "intolerant", None}
LIFE_CYCLE = {"annual", "biennial", "perennial", None}
DANGER = {"none", "mild", "serious", "deadly"}
RATING = {"choice", "edible", "edible-with-care", "inedible", "poisonous", "deadly",
          "psychoactive", "unknown"}
FRAGMENT = {"so", "that", "not", "and", "or", "which", "but", "then"}
RECORD = {
    None: ["id", "names", "scientific", "rank", "stands_for", "distinct_from", "lookalikes",
           "tier", "status", "inclusion", "group", "life_cycle", "habitat", "season", "form",
           "edibility", "products", "lore", "game_fit", "sources"],
    "habitat": ["range", "ecosystem", "climate", "elevation_m", "substrate", "hosts", "niche",
                "strata", "shade_tolerance", "period"],
    "climate": ["temperature", "moisture", "note"],
    "season": ["flowering", "fruiting", "foliage", "note"],
    "form": ["habit", "height_m", "spread_m", "leaves", "flowers", "flower_size_cm", "fruit",
             "underground", "armature", "smell", "notable"],
    "edibility": ["rating", "edible_parts", "preparation", "toxins", "effects", "cultivated",
                  "market"],
    "products": ["food", "medicinal", "psychoactive", "fibre", "dyes", "other"],
    "lore": ["folklore", "cultures", "symbolism", "notable_individuals"],
    "game_fit": ["fields", "dimensions", "hooks"],
}
ID = re.compile(r"^[a-z0-9]+(-[a-z0-9]+)*$")


class Report:
    def __init__(self):
        self.errors, self.warnings = [], []

    def error(self, where, msg):
        self.errors.append(f"{where}: {msg}")

    def warn(self, where, msg):
        self.warnings.append(f"{where}: {msg}")


def load_list(path):
    with open(path) as f:
        return yaml.safe_load(f) or []


def ids_in(directory):
    ids = set()
    for path in glob.glob(os.path.join(directory, "*.yaml")):
        with open(path) as f:
            ids.update(re.findall(r"^- id: (\S+)", f.read(), re.M))
    return ids


def ref_id(item):
    return str(item).split(":")[0].strip()


def check_keys(rep, where, obj, expected):
    if not isinstance(obj, dict):
        rep.error(where, "not a mapping")
        return False
    keys = list(obj.keys())
    if keys != expected:
        missing = [k for k in expected if k not in keys]
        extra = [k for k in keys if k not in expected]
        rep.error(where, f"keys: missing {missing}, unexpected {extra}" if missing or extra
                  else "keys out of order")
        return False
    return True


def check_range(rep, where, value):
    if value is None or isinstance(value, (int, float)):
        return
    if (isinstance(value, list) and len(value) == 2
            and all(isinstance(v, (int, float)) for v in value) and value[0] <= value[1]):
        return
    rep.error(where, f"expected null, a number or [low, high]: {value!r}")


def check_bands(rep, where, value, order):
    check_list(rep, where, value, order)
    if isinstance(value, list) and all(v in order for v in value):
        idx = [order.index(v) for v in value]
        if idx != sorted(idx):
            rep.error(where, "bands out of order")
        elif idx and idx != list(range(idx[0], idx[-1] + 1)):
            rep.warn(where, "bands skip a step (a range lists every band it spans)")


def check_list(rep, where, value, allowed=None, nonempty=False):
    if not isinstance(value, list):
        rep.error(where, "not a list")
        return
    for v in value:
        if isinstance(v, str) and v.count("(") != v.count(")"):
            rep.error(where, f"unbalanced parentheses, perhaps split at a comma: {v!r}")
    if nonempty and not value:
        rep.error(where, "empty")
    if len(set(map(str, value))) != len(value):
        rep.error(where, "duplicate items")
    if allowed is not None:
        bad = [v for v in value if v not in allowed]
        if bad:
            rep.error(where, f"not allowed: {bad}")


def check_candidates(rep):
    trees, fungi = ids_in(TREES), ids_in(FUNGI)
    cands, drafted = {}, set()
    for path in sorted(glob.glob(os.path.join(PLANTS, "regions", "*.yaml"))):
        region = os.path.basename(path)[:-5]
        drafted.add(region)
        if region not in REGIONS:
            rep.error(f"regions/{region}.yaml", "not a region")
        for e in load_list(path):
            where = f"regions/{region}.yaml {e.get('id') if isinstance(e, dict) else e}"
            if not isinstance(e, dict) or list(e.keys()) != CANDIDATE_KEYS:
                keys = list(e.keys()) if isinstance(e, dict) else []
                rep.error(where, f"keys: missing {[k for k in CANDIDATE_KEYS if k not in keys]}, "
                                 f"unexpected {[k for k in keys if k not in CANDIDATE_KEYS]}"
                          if set(keys) != set(CANDIDATE_KEYS) else "keys out of order")
                continue
            i = e["id"]
            if not isinstance(i, str) or not ID.match(i):
                rep.error(where, "id not kebab-case")
            if i in cands:
                rep.error(where, f"duplicate id (also in {cands[i]['region']})")
            if i in trees:
                rep.error(where, "id collides with a tree id (the tree catalogue wins)")
            if i in fungi:
                rep.error(where, "id collides with a fungus id")
            if e["region"] != region:
                rep.error(where, f"region field says {e['region']}")
            cands[i] = e
    for i, e in cands.items():
        where = f"regions/{e['region']}.yaml {i}"
        if e["rank"] not in RANK:
            rep.error(where, f"rank {e['rank']!r}")
        if e["tier"] not in TIER:
            rep.error(where, f"tier {e['tier']!r}")
        if e["status"] not in STATUS:
            rep.error(where, f"status {e['status']!r}")
        if e["group"] not in GROUP:
            rep.error(where, f"group {e['group']!r}")
        check_list(rep, where + " inclusion", e["inclusion"], INCLUSION, nonempty=True)
        check_list(rep, where + " names", e["names"], nonempty=True)
        for k in ("stands_for", "distinct_from", "lookalikes"):
            check_list(rep, f"{where} {k}", e[k])
        inc = e["inclusion"] or []
        if e["tier"] == 3 and len(inc) < 2 and "lookalike" not in inc:
            rep.error(where, "tier 3 needs two criteria or a lookalike pair")
        if e["rank"] == "group" and not e["stands_for"]:
            rep.warn(where, "rank group with empty stands_for")
        if not e["why"] or not str(e["why"]).strip():
            rep.error(where, "no why")
        lk = e["lookalikes"] or []
        if lk and "lookalike" not in inc and not any(
                "lookalike" in (cands[l]["inclusion"] or []) for l in lk if l in cands):
            rep.warn(where, "has lookalikes but neither side is tagged lookalike")
        for l in lk:
            if l == i:
                rep.error(where, "lookalike names itself")
            elif l in cands:
                if i not in (cands[l]["lookalikes"] or []):
                    rep.error(where, f"lookalike {l} does not link back")
            elif l in trees or l in fungi:
                rep.error(where, f"lookalike {l} is a tree or fungus, not a plant")
            elif len(drafted) < len(REGIONS):
                rep.warn(where, f"lookalike {l} is not a candidate yet")
            else:
                rep.error(where, f"lookalike {l} is not a candidate")
        for d in e["distinct_from"] or []:
            r = ref_id(d)
            if r == i:
                rep.error(where, "distinct_from names itself")
            elif r not in cands and r not in trees and r not in fungi:
                (rep.warn if len(drafted) < len(REGIONS) else rep.error)(
                    where, f"distinct_from {r} is not a plant, tree or fungus id (yet)")
    return cands


def check_record(rep, where, e, cands, records, others):
    if not check_keys(rep, where, e, RECORD[None]):
        return
    c = cands.get(e["id"])
    if c is None:
        rep.error(where, "not in any candidate list")
    else:
        for k in ("scientific", "tier", "group", "status", "rank"):
            if c[k] != e[k]:
                rep.warn(where, f"{k} differs from the candidate ({c[k]!r} -> {e[k]!r})")
    if e["rank"] not in RANK:
        rep.error(where, f"rank {e['rank']!r}")
    if e["tier"] not in TIER:
        rep.error(where, f"tier {e['tier']!r}")
    if e["status"] not in STATUS:
        rep.error(where, f"status {e['status']!r}")
    if e["group"] not in GROUP:
        rep.error(where, f"group {e['group']!r}")
    if e["life_cycle"] not in LIFE_CYCLE:
        rep.error(where, f"life_cycle {e['life_cycle']!r}")
    check_list(rep, where + " inclusion", e["inclusion"], INCLUSION, nonempty=True)
    check_list(rep, where + " names", e["names"], nonempty=True)
    check_list(rep, where + " stands_for", e["stands_for"])
    check_list(rep, where + " distinct_from", e["distinct_from"])
    for d in e["distinct_from"] or []:
        r = ref_id(d)
        if r not in cands and r not in others:
            rep.error(where, f"distinct_from {r} is not a plant, tree or fungus id")
    if not isinstance(e["lookalikes"], list):
        rep.error(where, "lookalikes not a list")
    else:
        for l in e["lookalikes"]:
            lw = f"{where} lookalike {l.get('id') if isinstance(l, dict) else l}"
            if not check_keys(rep, lw, l, ["id", "danger", "tell"]):
                continue
            if l["danger"] not in DANGER:
                rep.error(lw, f"danger {l['danger']!r}")
            if not l["tell"]:
                rep.error(lw, "no tell")
            if l["id"] not in cands:
                rep.error(lw, "not a candidate")
            elif l["id"] in records:
                back = {x.get("id"): x for x in records[l["id"]]["lookalikes"] or []
                        if isinstance(x, dict)}
                if e["id"] not in back:
                    rep.error(lw, "record does not link back")
                elif back[e["id"]].get("danger") != l["danger"]:
                    rep.error(lw, f"danger differs from the other side "
                                  f"({back[e['id']].get('danger')!r})")
            else:
                rep.warn(lw, "record not written yet")
            if c is not None and l["id"] not in (c["lookalikes"] or []):
                rep.warn(lw, "not a lookalike in the candidate list")
    h = e["habitat"]
    if check_keys(rep, where + " habitat", h, RECORD["habitat"]):
        if check_keys(rep, where + " climate", h["climate"], RECORD["climate"]):
            check_bands(rep, where + " temperature", h["climate"]["temperature"], TEMPERATURE)
            check_bands(rep, where + " moisture", h["climate"]["moisture"], MOISTURE)
        check_range(rep, where + " elevation_m", h["elevation_m"])
        check_list(rep, where + " strata", h["strata"], STRATA)
        if h["shade_tolerance"] not in SHADE:
            rep.error(where, f"shade_tolerance {h['shade_tolerance']!r}")
        check_list(rep, where + " hosts", h["hosts"])
        for t in h["hosts"] or []:
            if t not in others:
                rep.warn(where, f"host {t!r} is not a tree id")
        p = h["period"]
        prehistoric = "prehistoric" in e["inclusion"]
        if p is None:
            if prehistoric and e["status"] == "extinct":
                rep.error(where, "prehistoric entry needs period {name, age_ma}")
        elif not prehistoric:
            rep.error(where, "period set on an entry not tagged prehistoric")
        elif not (isinstance(p, dict) and list(p) == ["name", "age_ma"] and p["name"]
                  and p["age_ma"] is not None):
            rep.error(where, "period must be {name, age_ma}")
        else:
            check_range(rep, where + " age_ma", p["age_ma"])
    s = e["season"]
    if check_keys(rep, where + " season", s, RECORD["season"]):
        check_list(rep, where + " flowering", s["flowering"], set(range(1, 13)))
        check_list(rep, where + " fruiting", s["fruiting"], set(range(1, 13)))
    f = e["form"]
    if check_keys(rep, where + " form", f, RECORD["form"]):
        for k in ("height_m", "spread_m", "flower_size_cm"):
            check_range(rep, f"{where} {k}", f[k])
    ed = e["edibility"]
    if check_keys(rep, where + " edibility", ed, RECORD["edibility"]):
        if ed["rating"] not in RATING:
            rep.error(where, f"edibility rating {ed['rating']!r}")
        check_list(rep, where + " edible_parts", ed["edible_parts"])
        check_list(rep, where + " toxins", ed["toxins"])
        if ed["rating"] in ("poisonous", "deadly", "psychoactive") and not ed["effects"]:
            rep.warn(where, f"rating {ed['rating']} but no effects")
    for sec in ("products", "lore"):
        if check_keys(rep, f"{where} {sec}", e[sec], RECORD[sec]):
            for k, v in e[sec].items():
                check_list(rep, f"{where} {sec}.{k}", v)
    g = e["game_fit"]
    if check_keys(rep, where + " game_fit", g, RECORD["game_fit"]):
        if not isinstance(g["fields"], dict):
            rep.error(where, "game_fit.fields not a mapping")
        check_list(rep, where + " dimensions", g["dimensions"])
        check_list(rep, where + " hooks", g["hooks"])
        for x in (g["hooks"] or [])[1:]:
            if isinstance(x, str) and x.split()[:1] and x.split()[0] in FRAGMENT:
                rep.warn(where, f"hook looks like a fragment split at a comma: {x!r}")
    check_list(rep, where + " sources", e["sources"], nonempty=True)
    for u in e["sources"] or []:
        if not (isinstance(u, str) and re.match(r"https?://\S+$", u)):
            rep.warn(where, f"source is not a bare URL: {u!r}")


def header(path):
    region = os.path.basename(path)[:-5]
    es = load_list(path)
    tiers = collections.Counter(e["tier"] for e in es)
    inc = collections.Counter(x for e in es for x in e["inclusion"] or [])
    grp = collections.Counter(e["group"] for e in es)
    genera = collections.Counter(str(e["scientific"]).split()[0] for e in es if e["scientific"])
    big = ", ".join(f"{g} {n}" for g, n in sorted(genera.items()) if n >= 5) or "none"
    print(f"# Plant candidates: {region}. Fields per design/plants.md.")
    print(f"# Total: {len(es)}; tiers: " + ", ".join(f"{t}: {tiers[t]}" for t in (1, 2, 3)))
    print("# Inclusion: " + ", ".join(f"{k} {inc[k]}" for k in INCLUSION if inc[k]))
    print("# Groups: " + ", ".join(f"{k} {grp[k]}" for k in GROUP if grp[k]))
    print(f"# Genera with 5+ entries: {big}")


def main(argv):
    if len(argv) == 3 and argv[1] == "--header":
        header(argv[2])
        return 0
    rep = Report()
    cands = check_candidates(rep)
    others = ids_in(TREES) | ids_in(FUNGI)
    all_files = sorted(glob.glob(os.path.join(PLANTS, "catalog", "*.yaml")))
    records, origin = {}, {}
    for path in all_files:
        for e in load_list(path):
            if isinstance(e, dict) and "id" in e:
                if e["id"] in records:
                    rep.error(os.path.basename(path), f"{e['id']} already in {origin[e['id']]}")
                records[e["id"]] = e
                origin[e["id"]] = os.path.basename(path)
    targets = [os.path.abspath(a) for a in argv[1:]] or all_files
    for path in targets:
        for e in load_list(path):
            check_record(rep, f"catalog/{os.path.basename(path)} "
                              f"{e.get('id') if isinstance(e, dict) else e}",
                         e, cands, records, others)
    for w in rep.warnings:
        print("warning:", w)
    for e in rep.errors:
        print("error:", e)
    print(f"{len(cands)} candidates, {len(records)} records; "
          f"{len(rep.errors)} errors, {len(rep.warnings)} warnings")
    return 1 if rep.errors else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))

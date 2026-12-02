#!/usr/bin/env python3
"""Check the fungus catalogue (flora/fungi, design/fungi.md): the candidate
lists in design/fungi/regions/ and the full records in design/fungi/catalog/.
Errors are schema violations or broken references (including a lookalike
pair whose two records give different dangers); warnings are things worth
a look (a host that is not a tree id, a lookalike whose record isn't written
yet). Exits 1 if there are errors. Needs PyYAML.

usage:
  fungi_check.py              check candidates and every catalog file
  fungi_check.py FILE...      check candidates and only these catalog files
"""
import glob
import os
import re
import sys

import yaml

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..")
FUNGI = os.path.join(ROOT, "design", "fungi")
TREES = os.path.join(ROOT, "design", "trees", "regions")

RANK = {"species", "genus", "group"}
STATUS = {"extant", "extinct-in-wild", "extinct"}
TIER = {1, 2, 3}
INCLUSION = {"well-known", "folklore", "cultural", "striking", "edible", "poisonous",
             "psychoactive", "medicinal", "product", "ecological", "lookalike", "prehistoric"}
KIND = {"agaric", "bolete", "bracket", "tooth", "coral", "club", "chanterelle", "puffball",
        "stinkhorn", "jelly", "cup", "truffle", "crust", "mould", "yeast", "parasite", "lichen",
        "slime-mould", "microfossil", None}
TEMPERATURE = ["cold", "cool-temperate", "warm-temperate", "subtropical", "tropical"]
MOISTURE = ["arid", "semi-arid", "seasonally-dry", "subhumid", "humid", "wet"]
TROPHIC = {"mycorrhizal", "saprotrophic", "parasitic", "lichenized", "endophyte", "mixed"}
STRATA = {"emergent", "canopy", "understory", "shrub", "herbaceous", "floor", "open",
          "underground"}
DANGER = {"none", "mild", "serious", "deadly"}
FRAGMENT = {"so", "that", "not", "and", "or", "which", "but", "then"}
RATING = {"choice", "edible", "edible-with-care", "inedible", "poisonous", "deadly",
          "psychoactive", "unknown"}

CANDIDATE_KEYS = ["id", "names", "scientific", "rank", "stands_for", "distinct_from",
                  "lookalikes", "split_from", "tier", "status", "inclusion", "kind", "region",
                  "why"]
RECORD = {
    None: ["id", "names", "scientific", "rank", "stands_for", "distinct_from", "lookalikes",
           "tier", "status", "inclusion", "kind", "habitat", "season", "form", "edibility",
           "products", "lore", "game_fit", "sources"],
    "habitat": ["range", "ecosystem", "climate", "elevation_m", "trophic", "substrate", "hosts",
                "niche", "strata", "period"],
    "climate": ["temperature", "moisture", "note"],
    "season": ["fruiting", "persistent", "note"],
    "form": ["habit", "cap_cm", "height_cm", "colour", "underside", "flesh", "bruising",
             "smell", "spore_print", "bioluminescent", "lifespan", "notable"],
    "edibility": ["rating", "preparation", "toxins", "effects", "cultivated", "market"],
    "products": ["food", "medicinal", "psychoactive", "dyes", "fermentation", "material",
                 "other"],
    "lore": ["folklore", "cultures", "symbolism", "notable_individuals"],
    "game_fit": ["fields", "dimensions", "hooks"],
}


class Report:
    def __init__(self):
        self.errors, self.warnings = [], []

    def error(self, where, msg):
        self.errors.append(f"{where}: {msg}")

    def warn(self, where, msg):
        self.warnings.append(f"{where}: {msg}")


def load_list(path):
    with open(path) as f:
        data = yaml.safe_load(f)
    return data or []


def tree_ids():
    ids = set()
    for path in glob.glob(os.path.join(TREES, "*.yaml")):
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
        if missing or extra:
            rep.error(where, f"keys: missing {missing}, unexpected {extra}")
        else:
            rep.error(where, "keys out of order")
        return False
    return True


def check_list(rep, where, value, allowed=None, ordered=None, nonempty=False):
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
    if ordered is not None and all(v in ordered for v in value):
        idx = [ordered.index(v) for v in value]
        if idx != sorted(idx):
            rep.error(where, "bands out of order")
        elif idx and idx != list(range(idx[0], idx[-1] + 1)):
            rep.warn(where, "bands skip a step (a range lists every band it spans)")


def check_range(rep, where, value):
    if value is None:
        return
    if (isinstance(value, list) and len(value) == 2
            and all(isinstance(v, (int, float)) for v in value) and value[0] <= value[1]):
        return
    if isinstance(value, (int, float)):
        return
    rep.error(where, f"expected null, a number or [low, high]: {value!r}")


def check_candidates(rep, trees):
    """All candidate lists; returns {id: candidate}."""
    cands = {}
    for path in sorted(glob.glob(os.path.join(FUNGI, "regions", "*.yaml"))):
        region = os.path.basename(path)[:-5]
        for e in load_list(path):
            where = f"regions/{region}.yaml {e.get('id')}"
            if not check_keys(rep, where, e, CANDIDATE_KEYS):
                continue
            if e["id"] in cands:
                rep.error(where, f"duplicate id (also in {cands[e['id']]['region']})")
            if e["id"] in trees:
                rep.error(where, "id collides with a tree id")
            if e["region"] != region:
                rep.error(where, f"region field says {e['region']}")
            cands[e["id"]] = e
    for i, e in cands.items():
        where = f"regions/{e['region']}.yaml {i}"
        check_common(rep, where, e)
        for l in e["lookalikes"] or []:
            if l not in cands:
                rep.error(where, f"lookalike {l} is not a candidate")
            elif i not in (cands[l]["lookalikes"] or []):
                rep.error(where, f"lookalike {l} does not link back")
        for d in e["distinct_from"] or []:
            if ref_id(d) not in cands and ref_id(d) not in trees:
                rep.error(where, f"distinct_from {ref_id(d)} is neither a fungus nor a tree")
    return cands


def check_common(rep, where, e):
    if e["rank"] not in RANK:
        rep.error(where, f"rank {e['rank']!r}")
    if e["tier"] not in TIER:
        rep.error(where, f"tier {e['tier']!r}")
    if e["status"] not in STATUS:
        rep.error(where, f"status {e['status']!r}")
    if e["kind"] not in KIND:
        rep.error(where, f"kind {e['kind']!r}")
    check_list(rep, where + " inclusion", e["inclusion"], INCLUSION, nonempty=True)
    check_list(rep, where + " names", e["names"], nonempty=True)
    for k in ("stands_for", "distinct_from"):
        check_list(rep, f"{where} {k}", e[k])
    if any(ref_id(d) == e["id"] for d in e["distinct_from"] or []):
        rep.error(where, "distinct_from names itself")


def check_record(rep, where, e, cands, records, trees):
    if not check_keys(rep, where, e, RECORD[None]):
        return
    check_common(rep, where, e)
    c = cands.get(e["id"])
    if c is None:
        rep.error(where, "not in any candidate list")
    else:
        for k in ("scientific", "tier", "kind", "status"):
            if c[k] != e[k]:
                rep.warn(where, f"{k} differs from the candidate ({c[k]!r} -> {e[k]!r})")
    # lookalikes: [{id, danger, tell}]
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
    for d in e["distinct_from"] or []:
        if ref_id(d) not in cands and ref_id(d) not in trees:
            rep.error(where, f"distinct_from {ref_id(d)} is neither a fungus nor a tree")
    h = e["habitat"]
    if check_keys(rep, where + " habitat", h, RECORD["habitat"]):
        if check_keys(rep, where + " climate", h["climate"], RECORD["climate"]):
            check_list(rep, where + " temperature", h["climate"]["temperature"], TEMPERATURE,
                       TEMPERATURE)
            check_list(rep, where + " moisture", h["climate"]["moisture"], MOISTURE, MOISTURE)
        check_range(rep, where + " elevation_m", h["elevation_m"])
        if h["trophic"] not in TROPHIC | {None}:
            rep.error(where, f"trophic {h['trophic']!r}")
        check_list(rep, where + " strata", h["strata"], STRATA)
        check_list(rep, where + " hosts", h["hosts"])
        for t in h["hosts"] or []:
            if t not in trees:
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
        check_list(rep, where + " fruiting", s["fruiting"], set(range(1, 13)))
        if not isinstance(s["persistent"], bool):
            rep.error(where, "persistent not a boolean")
    f = e["form"]
    if check_keys(rep, where + " form", f, RECORD["form"]):
        check_range(rep, where + " cap_cm", f["cap_cm"])
        check_range(rep, where + " height_cm", f["height_cm"])
        if f["bioluminescent"] not in (True, False, None):
            rep.error(where, "bioluminescent not a boolean or null")
    ed = e["edibility"]
    if check_keys(rep, where + " edibility", ed, RECORD["edibility"]):
        if ed["rating"] not in RATING:
            rep.error(where, f"edibility rating {ed['rating']!r}")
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


def main(argv):
    rep = Report()
    trees = tree_ids()
    cands = check_candidates(rep, trees)
    all_files = sorted(glob.glob(os.path.join(FUNGI, "catalog", "*.yaml")))
    records, origin = {}, {}
    for path in all_files:
        for e in load_list(path):
            if isinstance(e, dict) and "id" in e:
                if e["id"] in records:
                    rep.error(os.path.basename(path), f"{e['id']} already in {origin[e['id']]}")
                records[e["id"]] = e
                origin[e["id"]] = os.path.basename(path)
    targets = [os.path.abspath(a) for a in argv] or all_files
    for path in targets:
        name = os.path.basename(path)
        for e in load_list(path):
            check_record(rep, f"catalog/{name} {e.get('id')}", e, cands, records, trees)
    for w in rep.warnings:
        print("warning:", w)
    for e in rep.errors:
        print("error:", e)
    print(f"{len(cands)} candidates, {len(records)} records; "
          f"{len(rep.errors)} errors, {len(rep.warnings)} warnings")
    return 1 if rep.errors else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))

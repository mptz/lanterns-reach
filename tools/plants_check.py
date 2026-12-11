#!/usr/bin/env python3
"""Check the plant catalogue's candidate lists (flora/plants, design/plants.md)
in design/plants/regions/. Errors are schema violations or broken references;
warnings are things worth a look (a lookalike in a region not drafted yet).
Exits 1 if there are errors. Needs PyYAML. Full-record checks come with step 3.

usage:
  plants_check.py                 check every candidate list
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
    for w in rep.warnings:
        print("warning:", w)
    for e in rep.errors:
        print("error:", e)
    print(f"{len(cands)} candidates; {len(rep.errors)} errors, {len(rep.warnings)} warnings")
    return 1 if rep.errors else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))

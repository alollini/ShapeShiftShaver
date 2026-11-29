#!/usr/bin/env python3
"""compare.py - compare ShapeShift Probe result files (first file = reference).

Usage: compare.py REF.txt OTHER.txt [OTHER2.txt ...] [-o report.txt]
Prints, per file, how many cases differ from the reference, grouped by
instruction, split into "defined" (a real difference) and "undefined or
implementation-specific" (the PowerPC books allow any result), with examples.
"""
import sys, os, json, collections

HERE = os.path.dirname(os.path.abspath(__file__))

def load(path):
    head, cases, groups_time = [], {}, {}
    data = open(path, "rb").read().decode("latin-1").replace("\r\n", "\n").replace("\r", "\n")
    grp = None
    for line in data.split("\n"):
        if not line: continue
        if line.startswith("## "): grp = line[3:].strip(); continue
        if line.startswith("# end") and grp: groups_time[grp] = line; continue
        if line.startswith("#") or line.startswith("bm"): head.append(line); continue
        p = line.split()
        if p[0].isdigit(): cases[int(p[0])] = p[1:]
    return head, cases, groups_time

def main(argv):
    out = None
    if "-o" in argv:
        i = argv.index("-o"); out = argv[i + 1]; argv = argv[:i] + argv[i + 2:]
    if not os.path.exists(os.path.join(HERE, "cases.json")):      # regenerate (deterministic)
        sys.path.insert(0, HERE); import gen_cases; gen_cases.main(HERE)
    meta = json.load(open(os.path.join(HERE, "cases.json")))["cases"]
    ref_path, others = argv[0], argv[1:]
    rh, rc, rt = load(ref_path)
    lines = [f"ShapeShift Probe comparison - reference: {os.path.basename(ref_path)}", ""]
    lines += ["Reference header:"] + ["  " + h for h in rh] + [""]
    for path in others:
        oh, oc, ot = load(path)
        lines += ["=" * 72, f"{os.path.basename(path)}", "=" * 72]
        lines += ["  " + h for h in oh]
        common = sorted(set(rc) & set(oc))
        lines.append(f"cases: reference {len(rc)}, this file {len(oc)}, compared {len(common)}")
        diff = collections.defaultdict(list)
        soft = collections.defaultdict(list)
        for i in common:
            if rc[i] != oc[i]:
                m = meta[i]
                (soft if m["notes"] else diff)[(m["g"], m["op"])].append(i)
        nd, ns = sum(map(len, diff.values())), sum(map(len, soft.values()))
        lines.append(f"different: {nd} defined results, {ns} undefined/implementation-specific")
        for title, table in (("DEFINED RESULTS THAT DIFFER (bugs on one side)", diff),
                             ("UNDEFINED / IMPLEMENTATION-SPECIFIC (knowledge, not bugs)", soft)):
            if not table: continue
            lines += ["", title]
            for (g, op), ids in sorted(table.items(), key=lambda kv: -len(kv[1])):
                total = sum(1 for m in meta if m["op"] == op and m["g"] == g)
                note = "; ".join(f"{k}: {v}" for k, v in meta[ids[0]]["notes"].items())
                lines.append(f"  {g:9s} {op:14s} {len(ids):5d} of {total:5d}  {note}")
                for i in ids[:2]:
                    lines.append(f"      ref   {i} {' '.join(rc[i])}")
                    lines.append(f"      this  {i} {' '.join(oc[i])}")
        lines.append("")
    text = "\n".join(lines) + "\n"
    if out: open(out, "w").write(text)
    print(text)

if __name__ == "__main__":
    main(sys.argv[1:])

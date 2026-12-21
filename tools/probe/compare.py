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
    lines = data.split("\n")
    # A journal that holds the probe's part among others (Gaia r27): only
    # from "# ShapeShift Probe" to "# done"; a plain probe file is all of it
    for i, line in enumerate(lines):
        if line.startswith("# ShapeShift Probe"):
            end = next((j for j in range(i, len(lines)) if lines[j].startswith("# done")), len(lines) - 1)
            lines = lines[i:end + 1]
            break
    for line in lines:
        if not line: continue
        if line.startswith("## "): grp = line[3:].strip(); continue
        if line.startswith("# end") and grp: groups_time[grp] = line; continue
        if line.startswith("#") or line.startswith("bm"): head.append(line); continue
        p = line.split()
        if p[0].isdigit(): cases[int(p[0])] = p[1:]
    return head, cases, groups_time

FLAGS = ("cr", "xer", "fs", "vs")

def fields(tokens):
    d = {}
    for t in tokens[1:]:
        k, _, v = t.partition("=")
        d[k] = v
    return d

def bg_gpr(i): return (0x9E3779B9 * (i + 1)) & 0xffffffff

def normalize(m, tokens):
    """Drop the parts of a result the PowerPC books leave undefined for this case."""
    d = fields(tokens)
    w = m["insns"][-1]; rt, rb = (w >> 21) & 31, (w >> 11) & 31
    notes = " ".join(m["notes"].values())
    ov = {(k, i): v for k, i, v in m["ov"]}
    if "high word" in notes:                               # fctiw/fctiwz/mffs: low word only
        for k in [k for k in d if k[0] == "f" and k[1:].isdigit()]: d[k] = d[k][8:]
    if "FPRF undefined" in notes and "fs" in d:
        d["fs"] = "%08x" % (int(d["fs"], 16) & ~0x0001f000)
    if m["op"] in ("mfxer", "mtxer", "mcrxr"):              # XER bits 16-23: reserved
        if "xer" in d: d["xer"] = "%08x" % (int(d["xer"], 16) & ~0x0000ff00)
        if m["op"] == "mfxer" and f"r{rt}" in d: d[f"r{rt}"] = "%08x" % (int(d[f"r{rt}"], 16) & ~0x0000ff00)
    if "rD undefined" in notes:                            # divw by 0 etc.: rD and CR0
        d.pop(f"r{rt}", None)
        if "cr" in d: d["cr"] = "%08x" % (int(d["cr"], 16) & 0x0fffffff)
    if m["op"] in ("stfs", "stfsu", "stfsx"):              # below single denormal range: undefined
        v = ov.get((1, rt))
        if v is not None and 0 <= ((v >> 52) & 0x7ff) < 874 and (v & 0x7fffffffffffffff):
            for k in [k for k in d if k[0] == "m"]: d.pop(k)
    if "other elements of vD undefined" in notes and f"v{rt}" in d:
        off = ov.get((0, rb), bg_gpr(rb)) & 15
        size = {"lvebx": 1, "lvehx": 2, "lvewx": 4}[m["op"]]
        off &= ~(size - 1)
        d[f"v{rt}"] = d[f"v{rt}"][2 * off:2 * (off + size)]
    return d

def classify(a, b):
    """'value' if any result register/memory differs, else the flag fields that differ"""
    fa, fb = fields(a), fields(b)
    keys = set(fa) | set(fb)
    if any(fa.get(k) != fb.get(k) for k in keys if k not in FLAGS):
        return "value"
    diff = [k for k in FLAGS if fa.get(k) != fb.get(k)]
    x = int(fa.get("xer", "0"), 16) ^ int(fb.get("xer", "0"), 16)
    v = int(fa.get("vs", "0"), 16) ^ int(fb.get("vs", "0"), 16)
    if diff == ["xer"] and not (x & ~0x0000ff00): return "xer-reserved"
    if diff == ["vs"] and not (v & 0x00010001): return "vscr-reserved"
    return "flags:" + "+".join(diff)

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
        diff = collections.defaultdict(list)      # defined, values differ
        flag = collections.defaultdict(list)      # defined, only status flags differ
        soft = collections.defaultdict(list)      # undefined / implementation-specific
        noise = collections.defaultdict(list)     # G4 run noise (see below)
        kinds = collections.Counter()
        for i in common:
            if rc[i] != oc[i]:
                m = meta[i]
                k = classify(rc[i], oc[i])
                # XER bits 16-23 changed by an instruction that does not touch XER:
                # the system sets them between instructions (two G4 runs differ there;
                # Mac OS X in Classic and, 16 Dec, Mac OS 9.2.2 started natively alike)
                if k == "xer-reserved" and m["op"] not in ("mfxer", "mtxer", "mcrxr"):
                    noise[(m["g"], m["op"])].append(i); kinds["G4 run noise"] += 1; continue
                na, nb = normalize(m, rc[i]), normalize(m, oc[i])
                if na == nb:                                       # differs only where undefined
                    soft[(m["g"], m["op"])].append(i); kinds["undefined-bits"] += 1; continue
                # vec-java: denormals in Java mode trap to the OS on the 7447A, so the G4
                # file holds Tiger's software emulation there, not the chip's result
                soft_note = m["g"] == "vec-java" or any(x in " ".join(m["notes"].values()) for x in ("estimate", "NI=1", "shift counts differ"))
                if not soft_note:
                    k = classify(["x"] + [f"{kk}={vv}" for kk, vv in na.items()], ["x"] + [f"{kk}={vv}" for kk, vv in nb.items()])
                if soft_note or k in ("xer-reserved", "vscr-reserved"):
                    soft[(m["g"], m["op"])].append(i); kinds["impl/undef"] += 1
                elif k == "value":
                    diff[(m["g"], m["op"])].append(i); kinds["value"] += 1
                else:
                    flag[(m["g"], m["op"])].append(i); kinds[k] += 1
        nd, nf, ns, nn = (sum(map(len, t.values())) for t in (diff, flag, soft, noise))
        lines.append(f"different: {nd} RESULT VALUES, {nf} status flags only, {ns} undefined/implementation-specific, {nn} G4 run noise")
        lines.append("  by kind: " + ", ".join(f"{k} {n}" for k, n in kinds.most_common()))
        for title, table in (("RESULT VALUES THAT DIFFER (registers or memory: real bugs on one side)", diff),
                             ("STATUS FLAGS ONLY (FPSCR/CR/XER/VSCR bits; results identical)", flag),
                             ("UNDEFINED / IMPLEMENTATION-SPECIFIC (knowledge, not bugs)", soft),
                             ("G4 RUN NOISE (XER bits 16-23 set by the system, Mac OS X or Mac OS 9, between instructions; not results)", noise)):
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

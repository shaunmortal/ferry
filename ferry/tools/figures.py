#!/usr/bin/env python3
"""figures: the README's charts, drawn from the stored results (no number is typed in by hand).

    tools/figures.py    write ferry/docs/at-a-glance.svg, planted-bugs.svg and reach.svg
"""
import json
from html import escape
from pathlib import Path

import report
import summary

ROOT = Path(__file__).resolve().parents[2]
DOCS = ROOT / "ferry" / "docs"
SANS = "Geist, -apple-system, 'Segoe UI', Helvetica, Arial, sans-serif"
MONO = "'Geist Mono', ui-monospace, SFMono-Regular, Menlo, monospace"
BG, CARD, LINE, INK, INK2, ACCENT, TRACK = "#f0f1fa", "#fff", "#d9dcef", "#14162b", "#5b6078", "#1a2ffb", "#dde1fd"
W = 1000


def svg(height, title, body):
    return (f'<svg xmlns="http://www.w3.org/2000/svg" width="{W}" height="{height}" viewBox="0 0 {W} {height}" '
            f'font-family="{SANS}" role="img">\n<title>{escape(title)}</title>\n'
            f'<rect width="{W}" height="{height}" rx="16" fill="{BG}"/>\n{body}</svg>\n')


def text(x, y, s, size=13, fill=INK, weight=400, anchor="start", family=None):
    fam = f' font-family="{family}"' if family else ""
    return (f'<text x="{x}" y="{y}" font-size="{size}" fill="{fill}" font-weight="{weight}" '
            f'text-anchor="{anchor}"{fam}>{escape(str(s))}</text>\n')


def bar(x, y, w, h, fill, r=4):
    """a bar from a square baseline on the left to a rounded end on the right"""
    if w <= 0:
        return ""
    r = min(r, w, h / 2)
    return (f'<path d="M{x} {y}H{x + w - r:.1f}Q{x + w:.1f} {y} {x + w:.1f} {y + r}V{y + h - r}'
            f'Q{x + w:.1f} {y + h} {x + w - r:.1f} {y + h}H{x}Z" fill="{fill}"/>\n')


def judged():
    """the judge's totals over every driver, as summary.py's last row counts them"""
    rows = [summary.row(json.loads(f.read_text())) for f in sorted(summary.RESULTS.glob("*.json"))]
    total = {k: sum(c[k] for _, _, c, _ in rows) for k in summary.CLASSES + ("differ",)}
    total["bound states"] = sum(b for _, b, _, _ in rows)
    total["bound drivers"] = sum(b > 0 for _, b, _, _ in rows)
    return len(rows), sum(n for n, _, _, _ in rows), total


def linux_bug_drivers():
    """the drivers named by the report's findings of Linux bugs still in torvalds/master"""
    return sorted({d for f in report.FINDINGS if f["kind"] == "bug" for d in f["title"].split(":")[0].split(", ")})


def caught(m):
    return m["caught_by"] if isinstance(m["caught_by"], int) else len(m["caught_by"])


def at_a_glance(mutants):
    drivers, states, t = judged()
    files, bus = summary.compared()
    explained = states - t["same"] - t["differ"]
    planted = [m for m in mutants if m["id"] != "control"]
    control = next(m for m in mutants if m["id"] == "control")
    patches = len(list((ROOT / "ferry" / "upstream").glob("*.patch")))
    applied = sum(len(f["title"].split(":")[0].split(", ")) for f in report.FINDINGS if "applied" in f.get("status", ""))
    tiles = [
        (f"{drivers}", "Linux v6.8 I2C drivers, unmodified", f"{t['bound drivers']} bind; {drivers - t['bound drivers']} fail probe on both sides"),
        (f"{states:,}", "random states of simulated chips", f"{t['bound states']:,} bound; Linux vs QNX in QEMU"),
        (f"{t['differ']}", "unexplained differences", f"{t['same']:,} identical, {explained} explained"),
        (f"{files + bus:,}", "results compared, judge + write-back", f"{files:,} sysfs, {bus:,} I2C"),
        (f"{len(linux_bug_drivers())}", "drivers with bugs still in Linux", f"{patches} fixes sent upstream, {applied} applied"),
        (f"{sum(caught(m) > 0 for m in planted)} of {len(planted)}", "bugs planted in the shim, caught",
         f"unchanged shim: {caught(control)} of {len(control['drivers'])} drivers differ"),
    ]
    pad, gap, th = 24, 16, 118
    tw = (W - 2 * pad - 2 * gap) / 3
    body = ""
    for i, (value, label, sub) in enumerate(tiles):
        x, y = pad + (i % 3) * (tw + gap), pad + (i // 3) * (th + gap)
        body += f'<rect x="{x:.1f}" y="{y}" width="{tw:.1f}" height="{th}" rx="10" fill="{CARD}" stroke="{LINE}"/>\n'
        body += text(f"{x + 18:.1f}", y + 50, value, 36, INK, 600)
        body += text(f"{x + 18:.1f}", y + 78, label, 14, INK, 500)
        body += text(f"{x + 18:.1f}", y + 98, sub, 13, INK2)
    title = (f"Ferry at a glance: {drivers} unmodified Linux v6.8 drivers on QNX 8.0 ({t['bound drivers']} bind), "
             f"{states:,} random states of simulated chips judged against Linux, {t['differ']} unexplained differences")
    return svg(2 * pad + 2 * th + gap, title, body)


def planted_bugs(mutants):
    rows = [m for m in mutants if m["id"] != "control"]
    lx, bx, bw, top, rh, bh = 24, 300, 500, 80, 28, 14
    body = text(lx, 36, "Bugs planted in Ferry's shim, one at a time", 18, INK, 600)
    body += text(lx, 58, "Bar: the judged drivers that use the broken code. Filled: those whose results then "
                         "differed from Linux.", 13, INK2)
    for i, m in enumerate(rows):
        y = top + i * rh
        n, c = len(m["drivers"]), caught(m)
        body += text(lx, y + 12, m["id"], 13, INK, family=MONO)
        body += f'<rect x="{bx}" y="{y}" width="{bw}" height="{bh}" rx="3" fill="{TRACK}"/>\n'
        body += bar(bx, y, bw * c / n, bh, ACCENT, 3)
        body += text(bx + bw + 14, y + 12, f"caught by {c} of {n}" if c else f"not caught ({n} drivers)", 13,
                     INK if c else INK2, 400 if c else 600)
    control = next(m for m in mutants if m["id"] == "control")
    y = top + len(rows) * rh + 14
    body += f'<line x1="{lx}" x2="{W - lx}" y1="{y - 10}" y2="{y - 10}" stroke="{LINE}"/>\n'
    body += text(lx, y + 12, f"The unchanged shim, run the same way: {caught(control)} of {len(control['drivers'])} "
                             "drivers differ from Linux.", 13, INK2)
    return svg(y + 30, "Bugs planted in Ferry's shim and how many drivers exposed each to the judge", body)


def reach():
    rows = json.loads(report.REACH.read_text())["drivers"]
    parts = [("judged against Linux", sum(r["result"] == "links" and r["judged"] for r in rows), ACCENT, CARD),
             ("build and link, not judged", sum(r["result"] == "links" and not r["judged"] for r in rows), "#7f8bf8", INK),
             ("compile, need a function the shim lacks", sum(r["result"] == "link fails" for r in rows), "#b9bff6", INK),
             ("stop at compile time", sum(r["result"] == "compile fails" for r in rows), "#d3d6ea", INK)]
    total = sum(n for _, n, _, _ in parts)
    built = parts[0][1] + parts[1][1]
    lx, top, bh, bw = 24, 74, 28, W - 48
    body = text(lx, 36, f"Linux v6.8's {total} single-file I2C drivers in IIO and hwmon, against Ferry's shim",
                18, INK, 600)
    body += text(lx, 58, f"{built} build and link without a change; Ferry judges {parts[0][1]} of them "
                         "(and bmp280, which has three files).", 13, INK2)
    x = lx
    for _, n, fill, ink in parts:
        w = bw * n / total
        body += f'<rect x="{x:.1f}" y="{top}" width="{max(w - 2, 0):.1f}" height="{bh}" rx="4" fill="{fill}"/>\n'
        body += text(f"{x + 10:.1f}", top + 19, n, 13, ink, 600)
        x += w
    kx = lx
    for name, _, fill, _ in parts:
        body += f'<rect x="{kx}" y="{top + bh + 22}" width="10" height="10" rx="2" fill="{fill}"/>\n'
        body += text(kx + 16, top + bh + 31, name, 13, INK)
        kx += 40 + len(name) * 6.6
    return svg(top + bh + 56, f"{built} of Linux v6.8's {total} single-file I2C drivers in IIO and hwmon build "
                              "against Ferry's shim unchanged", body)


def main():
    mutants = report.bench_view()["mutants"]
    for name, doc in (("at-a-glance", at_a_glance(mutants)), ("planted-bugs", planted_bugs(mutants)),
                      ("reach", reach())):
        (DOCS / f"{name}.svg").write_text(doc)
        print(f"wrote ferry/docs/{name}.svg")


if __name__ == "__main__":
    main()

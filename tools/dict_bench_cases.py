#!/usr/bin/env python3
"""A cases file (ui/dict_selftest.h's format) for measuring the dictionary with the real dictionaries in PPSSPP
(tests/ppsspp/dict.py --bench) and on the host (host/dict_tool.c): it is never committed, because the pages may be
games' text.

  python3 tools/dict_bench_cases.py --rubi-fixtures third_party/Rubi_for_vita/host/fixtures/word_lookup \\
      [--lines LINES.jsonl --pages 20 --row-chars 29] -o cases.tsv

--rubi-fixtures: Rubi for Vita's own lookup cases (expect.tsv on vocr_lines.tsv, public in its repository), each on the
overlay's sentence of its line as Rubi's test makes it (core/textfilter.c vjo_filter_lines with non_japanese_filter =
lines, then vjo_java_trim), the cursor at the first occurrence of `at`.
--lines: a JSON-lines file with a "text" each (Rubi's 3,000 sentence-readings test lines: local only); --pages of
three lines each, wrapped every --row-chars characters as a text box's rows, become readings cases.
"""
import argparse
import json
import re
from pathlib import Path

JAPANESE = re.compile("[\u3040-\u309f\u30a0-\u30ff\u4e00-\u9faf]")


def sentence(text: str) -> str:
    """Rubi's overlay sentence: lines with a Japanese character (vjo_filter_lines), trimmed (vjo_java_trim)."""
    kept = []
    for line in text.split("\n"):
        content = line[:-1] if line.endswith("\r") else line
        if JAPANESE.search(content):
            kept.append(content)
    joined = "\n".join(kept)
    b = joined.encode("utf-8")
    while b and b[-1] <= 0x20:
        b = b[:-1]
    while b and b[0] <= 0x20:
        b = b[1:]
    return b.decode("utf-8")


def esc(s: str) -> str:
    return s.replace("\t", " ").replace("\n", "\\n")


def wrap(text: str, row: int) -> str:
    return "\n".join(text[i:i + row] for i in range(0, len(text), row))


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--rubi-fixtures", type=Path)
    ap.add_argument("--lines", type=Path)
    ap.add_argument("--pages", type=int, default=20)
    ap.add_argument("--row-chars", type=int, default=29)
    ap.add_argument("--names", default="plaintext.vjdict,vndb-names.vjdict")
    ap.add_argument("-o", "--output", type=Path, required=True)
    args = ap.parse_args()
    out = [f"config\tlocal_dictionaries\t{args.names}", "config\tnames_first\tauto"]
    if args.rubi_fixtures:
        lines = {}
        for row in (args.rubi_fixtures / "vocr_lines.tsv").read_text("utf-8").splitlines():
            f = row.split("\t")
            if row.startswith("#") or len(f) < 6:
                continue
            lines[(f[0], f[1])] = sentence(f[5].replace("\\n", "\n"))
        n = 0
        for row in (args.rubi_fixtures / "expect.tsv").read_text("utf-8").splitlines():
            f = row.split("\t")
            if row.startswith("#") or len(f) < 7 or (f[0], f[1]) not in lines:
                continue
            s = lines[(f[0], f[1])]
            if f[2] not in s:
                continue
            n += 1
            # expected columns as Rubi's expect.tsv has them (span, spelling, reading); reads unknown: "-"
            out.append("\t".join(["lookup", f"rubi-{n}", esc(s), f[2], esc(f[3]), f[4], f[5], "-"]))
    if args.lines:
        texts = [json.loads(r)["text"] for r in args.lines.read_text("utf-8").splitlines() if r.strip()]
        step = max(1, len(texts) // (3 * args.pages))
        for p in range(args.pages):
            group = texts[p * 3 * step:p * 3 * step + 3]
            if len(group) < 3:
                break
            page = "\n".join(wrap(t, args.row_chars) for t in group)
            if len(page.encode("utf-8")) > 4095:
                continue
            out.append("\t".join(["readings", f"page-{p + 1}", esc(page), "-"]))
    args.output.write_text("\n".join(out) + "\n", encoding="utf-8")
    print(f"{args.output}: {sum(1 for o in out if o.startswith('lookup'))} lookups, "
          f"{sum(1 for o in out if o.startswith('readings'))} pages")


if __name__ == "__main__":
    main()

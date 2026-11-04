#!/usr/bin/env python3
"""The test dictionaries (never a real dictionary in the repository, AGENTS.md): tiny Yomitan-format ZIPs written
here, converted by Rubi for Vita's own converter (third_party/Rubi_for_vita/tools/convert_dictionary.py), as the
release's two files are made:

  plaintext.vjdict   format 3: frequency ranks from a rank-based frequency ZIP, posting hints with the lookup tables'
                     bits (--table-hints), the key filter, and a title in page 0, as Bee's Ultimate Dictionary has
                     (tools/prepare_plaintext.py adds the hints and the filter to the bundle the same way);
  vndb-names.vjdict  format 2 with the key filter and a title in page 0, as tools/prepare_vndb.py makes VNDB Names.

The words are a few dozen hand-written entries for the pages of fakevn and the cases in tests/dict/cases.tsv, with
English glosses written for these tests, and filler entries (ぢゑ… and ゐゑ…, which no text has) so that each file has
more than 420 keys: the converter gives a file a key filter only from 4 hash buckets on (FILTER_MIN_BUCKETS), and
the real files have one.

  python3 tools/make_dict_fixture.py -o DIR [--check]

--check builds the files twice and fails unless the bytes are the same (the PPSSPP and host tests compare file read
counts, which need the same file).
"""
import argparse
import hashlib
import io
import json
import sys
import tempfile
import zipfile
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "third_party" / "Rubi_for_vita" / "tools"))
from convert_dictionary import convert  # noqa: E402

WORDS_TITLE = "Rubi PSP test words"
NAMES_TITLE = "Rubi PSP test names"
FREQ_TITLE = "Test ranks"

# spelling, reading, Yomitan rules, gloss (a "\n" between lines), Jiten-style rank (0: unranked)
WORDS = [
    ("今日", "きょう", "", "today; this day\n今=now\n日=day, sun", 150),
    ("今日", "こんにち", "", "nowadays; these days\n今=now\n日=day, sun", 400),
    ("今日は", "こんにちは", "", "hello; good day", 1000),
    ("学校", "がっこう", "", "school\n学=study, learning\n校=school", 300),
    ("行く", "いく", "v5", "to go\n行=go, journey", 50),
    ("行く", "ゆく", "v5", "to go (literary)\n行=go, journey", 9000),
    ("図書館", "としょかん", "", "library\n図=map, drawing\n書=write\n館=building, hall", 2500),
    ("図書", "としょ", "", "books\n図=map, drawing\n書=write", 9000),
    ("本", "ほん", "", "book\n本=book, origin", 100),
    ("読む", "よむ", "v5", "to read\n読=read", 200),
    ("明日", "あした", "", "tomorrow\n明=bright\n日=day, sun", 250),
    ("明日", "あす", "", "tomorrow (formal)\n明=bright\n日=day, sun", 900),
    ("晴れる", "はれる", "v1", "to clear up (of weather)\n晴=clear up", 3000),
    ("いい", "いい", "adj-i", "good; fine", 40),
    ("彼女", "かのじょ", "", "she; girlfriend\n彼=he, that\n女=woman", 180),
    ("言う", "いう", "v5", "to say\n言=say, word", 30),
    ("窓", "まど", "", "window\n窓=window", 1500),
    ("外", "そと", "", "outside\n外=outside", 700),
    ("桜", "さくら", "", "cherry blossom\n桜=cherry", 2200),
    ("花びら", "はなびら", "", "petal\n花=flower", 8000),
    ("静か", "しずか", "", "quiet; calm\n静=quiet", 1200),
    ("散る", "ちる", "v5", "to fall (of blossoms); to scatter\n散=scatter", 6000),
    ("いる", "いる", "v1", "to be (of animate things)", 10),
    ("食べる", "たべる", "v1", "to eat\n食=eat, food", 312),
    ("ケーキ", "けーき", "", "cake", 2600),
    ("冷蔵庫", "れいぞうこ", "", "refrigerator\n冷=cool\n蔵=storehouse\n庫=warehouse", 4000),
    ("しまう", "しまう", "v5", "to put away; to finish doing", 400),
    ("おく", "おく", "v5", "to put; to leave as it is", 600),
    ("それから", "それから", "", "and then; after that", 500),
    ("私", "わたし", "", "I; me\n私=I, private", 32),
    ("渚", "なぎさ", "", "water's edge; beach\n渚=beach", 32728),
    ("時々", "ときどき", "", "sometimes\n時=time", 1100),
    ("三", "さん", "", "three\n三=three", 300),
    ("本", "ぼん", "", "counter for long cylindrical things\n本=book, origin", 0),
    ("来る", "くる", "vk", "to come\n来=come", 70),
    ("一樹", "いちじゅ", "", "a single tree\n一=one\n樹=tree", 0),
    ("長文", "ちょうぶん", "", "a long text: " + "long text, " * 600 + "\n長=long\n文=sentence", 0),
    ("は", "は", "", "topic particle", 5),
    ("へ", "へ", "", "particle of direction", 60),
    ("で", "で", "", "particle of place or means", 15),
    ("と", "と", "", "and; with; quotation particle", 8),
    ("も", "も", "", "also; too", 20),
    ("が", "が", "", "subject particle", 6),
    ("に", "に", "", "particle of place or time", 4),
    ("の", "の", "", "possessive particle", 3),
    ("を", "を", "", "object particle", 2),
    ("ね", "ね", "", "isn't it; right?", 90),
    ("か", "か", "", "question particle", 9),
]

# spelling, reading ("" as VNDB's names have none), gloss
NAMES = [
    ("桜", "", "Sakura (桜)"),
    ("なぎさ", "", "Nagisa"),
    ("わたし", "", "Watashi (a character)"),
    ("一樹", "", "Kazuki (一樹)"),
]

KANA = "あいうえおかきくけこさしすせそたちつてとなにぬねの"


def fillers(lead, count):
    """count entries no text has: lead and three kana."""
    out, n = [], len(KANA)
    for i in range(count):
        out.append(lead + KANA[i // (n * n) % n] + KANA[i // n % n] + KANA[i % n])
    return out


def write_zip(path, index, banks):
    with zipfile.ZipFile(path, "w", zipfile.ZIP_DEFLATED) as z:
        for name, data in [("index.json", index)] + banks:
            info = zipfile.ZipInfo(name, date_time=(2026, 11, 4, 0, 0, 0))  # fixed: the same bytes every time
            info.compress_type = zipfile.ZIP_DEFLATED
            z.writestr(info, json.dumps(data, ensure_ascii=False))


def put_title(path, title):
    """The dictionary's own name at page 0 bytes 192..255, as tools/prepare_vndb.py writes VNDB Names'."""
    with open(path, "r+b") as f:
        f.seek(192)
        f.write(title.encode("utf-8").ljust(64, b"\0"))


def build(out: Path):
    out.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix="rubi-dict-fixture-") as tmp:
        t = Path(tmp)
        rows = [[s, r, "", rules, 0, [g], i + 1, ""] for i, (s, r, rules, g, _) in enumerate(WORDS)]
        rows += [[s, s, "", "", 0, ["filler"], 1000 + i, ""] for i, s in enumerate(fillers("ぢゑ", 460))]
        write_zip(t / "words.zip", {"title": WORDS_TITLE, "revision": "1", "format": 3},
                  [("term_bank_1.json", rows)])
        freq = [[s, "freq", {"reading": r, "frequency": rank}] for s, r, _, _, rank in WORDS if rank]
        write_zip(t / "freq.zip", {"title": FREQ_TITLE, "revision": "1", "format": 3, "frequencyMode": "rank-based"},
                  [("term_meta_bank_1.json", freq)])
        names = [[s, r, "", "", 0, [g], i + 1, ""] for i, (s, r, g) in enumerate(NAMES)]
        names += [[s, "", "", "", 0, ["filler name"], 1000 + i, ""] for i, s in enumerate(fillers("ゐゑ", 460))]
        write_zip(t / "names.zip", {"title": NAMES_TITLE, "revision": "1", "format": 3},
                  [("term_bank_1.json", names)])
        words = out / "plaintext.vjdict"
        stats_w = convert([t / "words.zip"], words, max_definition_bytes=7000, frequency=t / "freq.zip",
                          table_hints=True)
        put_title(words, WORDS_TITLE)
        names_file = out / "vndb-names.vjdict"
        stats_n = convert([t / "names.zip"], names_file, max_definition_bytes=7000)
        put_title(names_file, NAMES_TITLE)
    return {p.name: hashlib.sha256(p.read_bytes()).hexdigest() for p in (words, names_file)}, stats_w, stats_n


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("-o", "--output", type=Path, required=True)
    ap.add_argument("--check", action="store_true", help="build twice and compare the bytes")
    args = ap.parse_args()
    sums, w, n = build(args.output)
    for stats, name in ((w, "plaintext.vjdict"), (n, "vndb-names.vjdict")):
        if not stats.get("filter_blocks"):
            print(f"{name}: no key filter ({stats.get('hash_buckets')} buckets)", file=sys.stderr)
            return 1
    if args.check:
        with tempfile.TemporaryDirectory(prefix="rubi-dict-fixture-again-") as again:
            sums2, _, _ = build(Path(again))
        if sums2 != sums:
            print(f"the fixture is not reproducible: {sums} != {sums2}", file=sys.stderr)
            return 1
    for name, digest in sums.items():
        size = (args.output / name).stat().st_size
        print(f"{name} {size} B sha256 {digest}")
    return 0


if __name__ == "__main__":
    sys.exit(main())

#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Black Hole News: the article database and the files made from it.

    bh_news_gen.py update [--db TSV] [--feeds-dir DIR] [--pages-dir DIR]
    bh_news_gen.py render --out DIR [--db TSV]

update reads the public feeds, fetches the page of each new match and adds it
to data/blackhole-news.tsv only when the link answers and the excerpt is on
that page. Rows are only ever added. render writes index.html, news.json and
feed.xml from the database, with no network. The app bundles the same table.

Only titles and at most MAX_WORDS words of each source's own summary. No
article text, no images, nothing written by a model. Feeds are read with
feedparser (BSD-2-Clause, tools/requirements-news.txt), used only here.
--feeds-dir and --pages-dir read saved files instead of the network (tests).

Exit status: 0; 1 when no feed could be read.
"""

import argparse
import csv
import datetime as dt
import hashlib
import html
import io
import json
import re
import sys
import time
import urllib.parse
import urllib.request
import urllib.robotparser
import xml.etree.ElementTree as ET
from html.parser import HTMLParser
from pathlib import Path

AGENT = "NCZ-BlackHole-News/1.0 (+https://ncz-os.com/blackhole/)"
MAX_WORDS = 25
MAX_ITEMS = 120  # on the page's front list and in news.json
MAX_SUBSCRIBED = 50  # in feed.xml
# In news.json; past this the oldest go. Under the apps' 2000 items and 2 MB.
MAX_APP_ITEMS = 1500
MAX_APP_BYTES = 1_900_000  # the apps refuse 2,000,000
MAX_BYTES = 5_000_000
PAUSE_S = 3  # arXiv asks for one request each three seconds
# The folder on the CDN. A file host serves no directory page, so the page is
# named by its file.
BASE_URL = "https://cdn.ncz-os.com/blackhole/news/"
PAGE_URL = BASE_URL + "index.html"
# The sourced-data format, then the day the row was added.
COLUMNS = ["object_id", "title", "outlet", "author", "date", "url", "excerpt", "added"]

CC_BY = "CC BY 4.0: web texts of releases, with credit"
# The allowlist. Nothing from any other host is kept or shown. Terms as read on
# 2026-12-25; docs/BLACKHOLE-NEWS.md has the verdicts, with what is left out.
# "quote": title, short excerpt and link. "link": title and link only.
# The apps hold the same hosts (ports/ios/app/News.swift).
SOURCES = [
    {
        "id": "nasa",
        "hosts": ("nasa.gov",),
        "outlet": "NASA",
        "feed": "https://www.nasa.gov/feed/",
        "terms": "Generally not subject to US copyright; credit NASA; no endorsement implied",
        "terms_url": "https://www.nasa.gov/nasa-brand-center/images-and-media/",
    },
    {
        "id": "chandra",
        "hosts": ("chandra.si.edu", "chandra.harvard.edu"),
        "outlet": "NASA Chandra X-ray Center",
        "feed": "https://chandra.si.edu/blog/rss.xml",
        "terms": "No claim to copyright; NASA guidelines; credit NASA/SAO",
        "terms_url": "https://chandra.harvard.edu/photo/image_use.html",
    },
    {
        "id": "hubble",
        "hosts": ("esahubble.org",),
        "outlet": "ESA/Hubble",
        "feed": "https://esahubble.org/news/feed/",
        "terms": CC_BY,
        "terms_url": "https://esahubble.org/copyright/",
    },
    {
        "id": "webb",
        "hosts": ("esawebb.org",),
        "outlet": "ESA/Webb",
        "feed": "https://esawebb.org/news/feed/",
        "terms": CC_BY,
        "terms_url": "https://esawebb.org/copyright/",
    },
    {
        "id": "eso",
        "hosts": ("eso.org",),
        "outlet": "ESO",
        "feed": "https://www.eso.org/public/news/feed/",
        "terms": CC_BY,
        "terms_url": "https://www.eso.org/public/outreach/copyright/",
    },
    {
        "id": "noirlab",
        "hosts": ("noirlab.edu",),
        "outlet": "NOIRLab",
        "feed": "https://noirlab.edu/public/news/feed/",
        "terms": CC_BY,
        "terms_url": "https://noirlab.edu/public/copyright/",
    },
    {
        "id": "alma",
        "hosts": ("almaobservatory.org",),
        "outlet": "ALMA",
        "feed": "https://www.almaobservatory.org/en/feed/",
        "verdict": "quote",
        "terms": CC_BY,
        "terms_url": "https://www.almaobservatory.org/en/copyright-notice/",
    },
    {
        "id": "universetoday",
        "hosts": ("universetoday.com",),
        "outlet": "Universe Today",
        "feed": "https://www.universetoday.com/feed/",
        "verdict": "quote",
        "terms": "CC BY 4.0, stated on the site",
        "terms_url": "https://www.universetoday.com/",
    },
    {
        "id": "keck",
        "hosts": ("keckobservatory.org",),
        "outlet": "W. M. Keck Observatory",
        "feed": "https://keckobservatory.org/feed/",
        "verdict": "link",
        "terms": "No reuse terms found: title and link only",
        "terms_url": "https://keckobservatory.org/",
    },
    {
        "id": "esa",
        "hosts": ("esa.int",),
        "outlet": "ESA",
        "feed": "https://www.esa.int/rss/science.rss",
        "verdict": "link",
        "terms": "Text is for personal, non-commercial use: title and link only",
        "terms_url": "https://www.esa.int/Services/Terms_and_conditions",
    },
    {
        # No feed: its pages and feeds are never fetched. Rows are added by hand.
        "id": "space",
        "hosts": ("space.com",),
        "outlet": "Space.com",
        "feed": None,
        "verdict": "link",
        "terms": "Title and link only",
        "terms_url": "https://www.space.com/terms-and-conditions",
    },
    {
        "id": "arxiv",
        "hosts": ("arxiv.org",),
        "outlet": "arXiv astro-ph.HE",
        "feed": "https://rss.arxiv.org/rss/astro-ph.HE",
        "terms": "Titles and abstracts are CC0 metadata; arXiv does not endorse this page",
        "terms_url": "https://info.arxiv.org/help/api/tou.html",
        "preprint": True,
        "limit": 4,  # a run: or preprints would bury everything else
    },
]

TOPICS = re.compile(
    r"\b(black[- ]holes?|neutron[- ]stars?|pulsars?|magnetars?|supernova(?:e|s)?|hypernova(?:e|s)?|"
    r"kilonova(?:e|s)?|gamma[- ]ray bursts?|GRBs?|quasars?|blazars?|active galactic nucle(?:us|i)|"
    r"tidal disruption|gravitational[- ]waves?|wormholes?|event horizons?|fast radio bursts?|"
    r"X-ray binar(?:y|ies))\b",
    re.IGNORECASE,
)

# The apps and the page name a few objects otherwise than the catalog does, as
# the data screens do (ALIASES in tools/bh_screens_gen.py).
APP_IDS = {"sgr-a-star": "sagittarius-a-star", "cyg-x1": "cygnus-x-1"}

# Names the name column does not spell the way a headline does.
EXTRA_ALIASES = {
    "sgr-a-star": ["Sgr A"],
    "m87-star": ["M87"],
    "m31-star": ["M31"],
    "cyg-x1": ["Cyg X-1"],
    "omega-cen-imbh": ["omega Centauri", "Omega Centauri"],
    "g1-imbh": ["Mayall II"],
}


class _Text(HTMLParser):
    """Feed HTML to plain paragraphs."""

    def __init__(self):
        super().__init__()
        self.parts, self.paragraphs, self._p, self._code = [], [], None, False

    def handle_starttag(self, tag, attrs):
        self._code = tag in ("script", "style")  # their content is not text
        if tag == "p":
            self._p = []
        self.parts.append(" ")

    def handle_endtag(self, tag):
        self._code = False
        if tag == "p" and self._p is not None:
            self.paragraphs.append(" ".join("".join(self._p).split()))
            self._p = None
        self.parts.append(" ")

    def handle_data(self, data):
        if self._code:
            return
        self.parts.append(data)
        if self._p is not None:
            self._p.append(data)


def plain(markup):
    """(all the text, the first paragraph with something in it or all the text)."""
    reader = _Text()
    reader.feed(markup or "")
    reader.close()
    whole = " ".join("".join(reader.parts).split())
    first = next((p for p in reader.paragraphs if len(p.split()) >= 8), whole)
    return whole, first


# Licenses as each site states them (read 2026-12-25 and 2026-12-29); a host
# that is not here has none recorded.
LICENSES = {
    "arxiv.org": "arXiv metadata, CC0 1.0",
    "eso.org": "CC BY 4.0",
    "esahubble.org": "CC BY 4.0",
    "esawebb.org": "CC BY 4.0",
    "noirlab.edu": "CC BY 4.0",
    "almaobservatory.org": "CC BY 4.0",
    "universetoday.com": "CC BY 4.0",
    "nasa.gov": "Credit: NASA",
    "chandra.si.edu": "Credit: NASA/SAO",
    "chandra.harvard.edu": "Credit: NASA/SAO",
}


def license_of(url):
    host = urllib.parse.urlsplit(url).hostname or ""
    return next((v for k, v in LICENSES.items() if host == k or host.endswith("." + k)), "")


def cut(text, words=MAX_WORDS):
    split = text.split()
    return text.strip() if len(split) <= words else " ".join(split[:words]) + " …"


def https(url):
    """The link as https, or None for anything that is not a plain web address."""
    url = (url or "").strip()
    if url.startswith("http://"):
        url = "https://" + url[len("http://") :]
    parts = urllib.parse.urlsplit(url)
    # The same rules as the app's (News.swift), which refuses a whole file.
    if (
        parts.scheme != "https"
        or not parts.netloc
        or "@" in parts.netloc
        or ":" in parts.netloc
        or len(url) > 500
        or any(c.isspace() for c in url)
    ):
        return None
    return url


def aliases(objects_tsv):
    """{catalog id: (display name, [names to look for])}."""
    found = {}
    with open(objects_tsv, encoding="utf-8", newline="") as f:
        lines = f.readlines()
    while lines and lines[0].startswith("#"):
        lines.pop(0)
    # Cells may be quoted and run over several lines.
    for row in csv.DictReader(io.StringIO("".join(lines)), delimiter="\t"):
        ident, name = row.get("id"), row.get("name") or ""
        if not ident or not name or name.startswith("Theory:"):
            continue
        head = re.split(r"\.\s+(?=[A-Z])", name)[0].rstrip(".")
        head = re.sub(r",\s*\d{4}-\d\d-\d\d.*$", "", head)
        names = []
        for piece in re.split(r"[,;()]| or | = | / |\bcalled\b", head):
            piece = piece.strip().strip('"')
            piece = re.sub(
                r"^(?:optical star |nucleus of (?:the )?|central galaxy of )", "", piece
            )
            if len(piece) < 4 and not re.fullmatch(r"M\d{1,3}\*?", piece):
                continue
            # A name has a capital and a digit or a second word; anything about
            # a group or a place around the object is not its name.
            if (
                not re.match(r"[A-Z0-9]", piece)
                or not re.search(r"[A-Z]", piece)
                or not re.search(r"\d|\*|\s", piece)
            ):
                continue
            if re.search(
                r"(?i)cluster|galaxy of|behind|field|first |published|detection| in |candidate|satellite",
                piece,
            ):
                continue
            names.append(piece)
        names += EXTRA_ALIASES.get(ident, [])
        display = (names[0] if names else head).strip()
        found[ident] = (display, sorted(set(names)))
    return found


def match(text, table):
    return sorted(
        ident
        for ident, (_, names) in table.items()
        if any(
            re.search(r"(?<![\w-])" + re.escape(n) + r"(?![\w+]|-\w)", text)
            for n in names
        )
    )


def one_line(text):
    """A cell: no tabs, no line breaks."""
    return " ".join(str(text or "").split())


def source_of(url):
    """The allowed source an address belongs to, or None."""
    host = urllib.parse.urlsplit(url).hostname or ""
    return next(
        (
            s
            for s in SOURCES
            if any(host == h or host.endswith("." + h) for h in s["hosts"])
        ),
        None,
    )


def parse(data, source, table):
    """One feed's entries about the topics, newest first: rows without "added"."""
    import feedparser  # update only: a build renders without it

    feed = feedparser.parse(io.BytesIO(data))
    if feed.bozo and not feed.entries:
        raise ValueError(f"not a feed: {feed.bozo_exception}")
    items = []
    for entry in feed.entries:
        title = plain(entry.get("title"))[0]
        url = https(entry.get("link"))
        when = entry.get("published_parsed") or entry.get("updated_parsed")
        if entry.get("arxiv_announce_type", "").startswith("replace"):
            continue  # an old paper, changed
        # The Picture of the Day's summary is its menu, and much of it is others' work.
        if title.startswith("APOD:"):
            continue
        summary = re.sub(
            r"^\s*arXiv:\S+\s+Announce Type:\s*\S+\s*Abstract:\s*",
            "",
            entry.get("summary", ""),
        )
        whole, first = plain(summary)
        if source.get("verdict") == "link":
            first = ""
        elif not first:
            continue
        if not (title and url and when and source_of(url) == source):
            continue
        looked = f"{title} {' '.join(whole.split()[:200])}"
        if not TOPICS.search(looked):
            continue
        items.append(
            {
                "title": title,
                "outlet": source["outlet"],
                "author": "",
                "date": time.strftime("%Y-%m-%d", when),
                "url": url,
                "excerpt": " ".join(first.split()[:MAX_WORDS]),
                "objects": match(looked, table),
            }
        )
    items.sort(key=lambda i: i["date"], reverse=True)
    return items


def squeeze(text):
    """For comparing: no spaces, one kind of quote."""
    text = html.unescape(text).translate(str.maketrans("‘’“”", "''\"\""))
    return "".join(text.split())


def on_page(excerpt, markup):
    return squeeze(excerpt) in squeeze(plain(markup)[0])


def read_db(path):
    if not Path(path).exists():
        return []
    with open(path, encoding="utf-8", newline="") as f:
        return [
            {c: row.get(c) or "" for c in COLUMNS}
            for row in csv.DictReader(f, delimiter="\t", quoting=csv.QUOTE_NONE)
        ]


def add_rows(path, rows, new):
    """The table with the new rows after the old ones, which stay as they are."""
    lines = ["\t".join(COLUMNS)] + [
        "\t".join(one_line(row[c]) for c in COLUMNS) for row in rows + new
    ]
    path = Path(path)
    temporary = path.with_name("." + path.name + ".new")
    temporary.write_text("\n".join(lines) + "\n", encoding="utf-8")
    temporary.replace(path)


def grouped(rows):
    """One item an address, with all its objects; newest first."""
    items = {}
    for row in rows:
        url = https(row["url"])
        source = url and source_of(url)
        if (
            not source
            or not re.fullmatch(r"\d{4}-\d\d-\d\d", row["date"])
            or not 0 < len(row["title"]) <= 400
            or not 0 < len(row["outlet"]) <= 100
        ):
            continue
        item = items.setdefault(
            url,
            {
                **{c: row[c] for c in ("title", "outlet", "author", "date", "added")},
                "url": url,
                "excerpt": ""
                if source.get("verdict") == "link"
                else cut(row["excerpt"])[:398],
                "license": license_of(url),
                "objects": [],
                "preprint": row["outlet"].startswith("arXiv"),
            },
        )
        # The database keeps the words as on the page; say here that they stop early.
        if item["excerpt"] and item["excerpt"][-1] not in ".!?…":
            item["excerpt"] += " …"
        if row["object_id"]:
            ident = APP_IDS.get(row["object_id"], row["object_id"])
            item["objects"] = sorted(set(item["objects"] + [ident]))
    return sorted(
        items.values(),
        key=lambda i: (i["date"], not i["preprint"], i["title"]),
        reverse=True,
    )


CSS = """
:root{color-scheme:dark}
body{margin:0;background:#000;color:#e8e6e3;font:17px/1.45 -apple-system,system-ui,sans-serif}
main{max-width:42rem;margin:0 auto;padding:1rem}
h1{font-size:1.6rem;margin:.5rem 0}
h2{font-size:1.15rem;line-height:1.3;margin:0 0 .3rem}
a{color:#ffb266}
article{border-top:1px solid #333;padding:1rem 0;overflow-wrap:anywhere}
p{margin:.3rem 0}
.meta,footer,.note{color:#a8a39c;font-size:.85rem}
.tags a{display:inline-block;border:1px solid #664a2e;border-radius:1rem;padding:.1rem .7rem;margin:.2rem .3rem 0 0;text-decoration:none}
.obj{display:none;border:1px solid #664a2e;border-radius:.8rem;padding:0 1rem 1rem;margin:1rem 0}
.obj:target{display:block}
footer{border-top:1px solid #333;margin-top:1rem;padding-top:1rem}
"""


def esc(text):
    return html.escape(str(text), quote=True)


def link(url, text):
    return f'<a href="{esc(url)}" rel="noopener noreferrer">{esc(text)}</a>'


def card(item, table):
    meta = [item["outlet"], item.get("author") or "", item["date"]]
    if item["preprint"]:
        meta.append("preprint, not peer reviewed")
    tags = "".join(
        f'<a href="#obj-{esc(o)}">{esc(table[o][0])}</a>'
        for o in item["objects"]
        if o in table
    )
    return (
        f"<article><h2>{link(item['url'], item['title'])}</h2>"
        f'<p class="meta">{esc(" · ".join(m for m in meta if m))}</p>'
        + (f"<p>{esc(item['excerpt'])}</p>" if item["excerpt"] else "")
        + (f'<p class="tags">{tags}</p>' if tags else "")
        + "</article>"
    )


def page(feed, table):
    """One file, no script, no request for anything else."""
    everything, items = feed["items"], feed["items"][:MAX_ITEMS]
    sections = []
    for ident, (name, _) in sorted(table.items()):
        own = [i for i in everything if ident in i["objects"]]
        body = (
            "".join(card(i, table) for i in own)
            or "<p>No recent news about this object.</p>"
        )
        sections.append(
            f'<section class="obj" id="obj-{esc(ident)}"><h2>News about {esc(name)}</h2>{body}'
            '<p><a href="#all">All news</a></p></section>'
        )
    credits = "".join(
        f"<li>{link(s['terms_url'], s['outlet'])}: {esc(s['terms'])}</li>"
        for s in feed["sources"]
    )
    return (
        '<!DOCTYPE html>\n<html lang="en"><head><meta charset="utf-8">'
        '<meta name="viewport" content="width=device-width,initial-scale=1">'
        "<meta http-equiv=\"Content-Security-Policy\" content=\"default-src 'none'; style-src 'unsafe-inline'\">"
        '<meta name="referrer" content="no-referrer">'
        '<link rel="alternate" type="application/atom+xml" title="Black Hole News" href="feed.xml">'
        f"<title>Black Hole News</title><style>{CSS}</style></head><body><main>"
        "<h1>Black Hole News</h1>"
        '<p class="note">Black holes and other extreme objects. Titles and opening words come from each '
        f"source; follow a title to read it there. Updated {esc(feed['updated'])}. "
        'Follow it in any reader with the <a href="feed.xml">feed</a>.</p>'
        + "".join(sections)
        + '<div id="all">'
        + ("".join(card(i, table) for i in items) or "<p>No news right now.</p>")
        + "</div><footer><p>Sources and their terms. Excerpts may be shortened, marked “…”. "
        "An article is not a measurement. No source endorses this page or the app. No cookies, no analytics.</p>"
        f"<ul>{credits}</ul></footer></main></body></html>\n"
    )


def atom(feed):
    """What a feed reader subscribes to."""
    ET.register_namespace("", "http://www.w3.org/2005/Atom")

    def node(parent, tag, text=None, **attrs):
        child = ET.SubElement(parent, "{http://www.w3.org/2005/Atom}" + tag, attrs)
        child.text = text
        return child

    root = ET.Element("{http://www.w3.org/2005/Atom}feed")
    node(root, "id", PAGE_URL)
    node(root, "title", "Black Hole News")
    node(root, "updated", feed["updated"] + "T00:00:00Z")
    node(root, "link", rel="self", href=BASE_URL + "feed.xml")
    node(root, "link", rel="alternate", href=PAGE_URL)
    node(node(root, "author"), "name", "NCZ Black Hole")
    for item in feed["items"][:MAX_SUBSCRIBED]:
        entry = node(root, "entry")
        node(entry, "id", item["url"])
        node(entry, "title", item["title"])
        node(entry, "link", href=item["url"])
        node(entry, "updated", item["date"] + "T00:00:00Z")
        node(node(entry, "author"), "name", item["author"] or item["outlet"])
        note = "Preprint, not peer reviewed. " if item["preprint"] else ""
        node(entry, "summary", f"{note}{item['excerpt']} ({item['outlet']})")
    return (
        '<?xml version="1.0" encoding="utf-8"?>\n'
        + ET.tostring(root, encoding="unicode")
        + "\n"
    )


_robots, _asked = {}, {}


def check_answer(asked, answered):
    """A redirect may not leave https, or the source that was asked."""
    if (
        not answered.startswith("https://")
        or not https(answered)
        or source_of(answered) != source_of(asked)
    ):
        raise OSError(f"redirected to {answered}")


def get(url):
    with urllib.request.urlopen(
        urllib.request.Request(url, headers={"User-Agent": AGENT}), timeout=60
    ) as reply:
        check_answer(url, reply.geturl())
        data = reply.read(MAX_BYTES + 1)
    if len(data) > MAX_BYTES:
        raise OSError("too large")
    return data


def fetch(url):
    """The bytes, if the site's robots rules allow it, no faster than they ask."""
    parts = urllib.parse.urlsplit(url)
    host = f"{parts.scheme}://{parts.netloc}"
    if host not in _robots:
        robots = urllib.robotparser.RobotFileParser()
        try:
            robots.parse(
                get(host + "/robots.txt").decode("utf-8", "replace").splitlines()
            )
        except urllib.error.HTTPError as error:
            if error.code != 404:
                raise
            robots.parse([])
        _robots[host] = robots
    robots = _robots[host]
    if not robots.can_fetch(AGENT, url):
        raise OSError("robots.txt does not allow it")
    wait = max(PAUSE_S, robots.crawl_delay(AGENT) or 0)
    time.sleep(max(0, _asked.get(host, -wait) + wait - time.monotonic()))
    _asked[host] = time.monotonic()
    return get(url)


def saved(directory, url):
    """A test's page for an address."""
    return (
        Path(directory) / (hashlib.sha256(url.encode()).hexdigest()[:16] + ".html")
    ).read_bytes()


def update(args):
    table = aliases(args.objects)
    rows = read_db(args.db)
    known = {https(r["url"]) for r in rows}
    today = dt.datetime.now(dt.timezone.utc).date().isoformat()
    new, read = [], 0
    feeds = [s for s in SOURCES if s["feed"]]
    for source in feeds:
        try:
            if args.feeds_dir:
                data = (Path(args.feeds_dir) / f"{source['id']}.xml").read_bytes()
            else:
                data = fetch(source["feed"])
            items = parse(data, source, table)
            read += 1
        except (OSError, ValueError) as error:
            print(f"bh_news_gen: {source['id']}: {error}", file=sys.stderr)
            continue
        fresh = [i for i in items if i["url"] not in known]
        for item in fresh[: source.get("limit", len(fresh))]:
            if item["url"] in known:
                continue  # listed twice in one feed
            try:
                raw = (
                    saved(args.pages_dir, item["url"])
                    if args.pages_dir
                    else fetch(item["url"])
                )
                if not on_page(item["excerpt"], raw.decode("utf-8", "replace")):
                    raise ValueError("the excerpt is not on the page")
            except (OSError, ValueError) as error:
                print(
                    f"bh_news_gen: not added: {item['url']}: {error}", file=sys.stderr
                )
                continue
            known.add(item["url"])
            new += [
                dict(item, object_id=o, added=today) for o in item["objects"] or [""]
            ]
    if not read:
        return 1
    if new:
        add_rows(args.db, rows, new)
    print(f"bh_news_gen: {len(new)} rows added from {read}/{len(feeds)} feeds")
    return 0


def listed(items):
    """For the apps: the newest, and what is about a catalog object, up to the
    apps' limit (the page keeps all of it)."""
    return [i for n, i in enumerate(items) if n < MAX_ITEMS or i["objects"]][
        :MAX_APP_ITEMS
    ]


def render(args):
    table = {APP_IDS.get(k, k): v for k, v in aliases(args.objects).items()}
    items = grouped(read_db(args.db))
    updated = args.date or max(
        (i["added"] or i["date"] for i in items), default="1970-01-01"
    )
    feed = {
        "schema": 1,
        "updated": updated,
        "sources": [
            {k: s[k] for k in ("id", "outlet", "feed", "terms", "terms_url")}
            for s in SOURCES
        ],
        "items": items,
    }
    out = Path(args.out)
    out.mkdir(parents=True, exist_ok=True)
    shown = listed(items)
    while True:
        data = json.dumps(dict(feed, items=shown), ensure_ascii=False, indent=1) + "\n"
        if len(data.encode()) <= MAX_APP_BYTES:
            break
        del shown[len(shown) * 9 // 10 :]  # the oldest
    for name, text in (
        ("news.json", data),
        ("feed.xml", atom(feed)),
        ("index.html", page(feed, table)),
    ):
        (out / f".{name}.new").write_text(text, encoding="utf-8")
        (out / f".{name}.new").replace(out / name)
    print(f"bh_news_gen: {len(items)} articles written to {out}")
    return 0


def main(argv=None):
    root = Path(__file__).resolve().parent.parent
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("command", choices=("update", "render"))
    ap.add_argument("--db", default=root / "data/blackhole-news.tsv")
    ap.add_argument("--objects", default=root / "data/blackhole-objects.tsv")
    ap.add_argument("--out")
    ap.add_argument(
        "--date", help="render: the day the files are as of (a build passes today)"
    )
    ap.add_argument("--feeds-dir")
    ap.add_argument("--pages-dir")
    args = ap.parse_args(argv)
    if args.command == "render":
        if not args.out:
            ap.error("render needs --out")
        return render(args)
    return update(args)


if __name__ == "__main__":
    sys.exit(main())

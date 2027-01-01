#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""tools/bh_news_gen.py. No network. The update tests need feedparser
(tools/requirements-news.txt) and are skipped without it."""

import contextlib
import hashlib
import importlib.util
import io
import json
import sys
import tempfile
import unittest
import xml.etree.ElementTree as ET
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "tools"))
import bh_news_gen as news

HAVE_FEEDPARSER = importlib.util.find_spec("feedparser") is not None
WORDS = " ".join(f"w{n}" for n in range(40))


def rss(*items):
    body = "".join(
        f"<item><title>{t}</title><link>{u}</link><pubDate>Fri, 18 Dec 2026 12:00:00 +0000</pubDate>"
        f"<description>{d}</description></item>"
        for t, u, d in items
    )
    return f'<?xml version="1.0"?><rss version="2.0"><channel><title>f</title>{body}</channel></rss>'


def row(**values):
    base = dict.fromkeys(news.COLUMNS, "")
    base.update(
        title="T",
        outlet="ESO",
        date="2026-12-01",
        url="https://www.eso.org/a",
        excerpt="words",
        added="2026-12-02",
    )
    base.update(values)
    return base


class Names(unittest.TestCase):
    def test_catalog_names(self):
        table = news.aliases(ROOT / "data/blackhole-objects.tsv")
        self.assertTrue(
            all(i and " " not in i and '"' not in i for i in table), "a broken row"
        )
        self.assertEqual(
            news.match("Seen: M87* and Cygnus X-1.", table), ["cyg-x1", "m87-star"]
        )
        self.assertEqual(news.match("The Virgo detector and M870", table), [])


class AppNames(unittest.TestCase):
    def test_the_apps_names_are_those_of_the_data_screens(self):
        import bh_screens_gen

        self.assertEqual(news.APP_IDS, bh_screens_gen.ALIASES)


class Words(unittest.TestCase):
    def test_scripts_are_not_the_page(self):
        markup = "<script>one two</script><style>three</style><p>four <b>fi</b>ve</p>"
        self.assertFalse(news.on_page("one two", markup))
        self.assertFalse(news.on_page("three", markup))
        self.assertTrue(news.on_page("four five", markup))


class Redirects(unittest.TestCase):
    def test_stay_with_the_source(self):
        asked = "https://www.nasa.gov/a"
        news.check_answer(asked, "https://science.nasa.gov/b")
        for answered in (
            "https://evil.example/a",
            "https://www.eso.org/a",
            "http://www.nasa.gov/a",
        ):
            with self.assertRaises(OSError):
                news.check_answer(asked, answered)


class Render(unittest.TestCase):
    def render(self, rows):
        with tempfile.TemporaryDirectory() as tmp:
            db = Path(tmp) / "db.tsv"
            news.add_rows(db, [], rows)
            with contextlib.redirect_stdout(io.StringIO()):
                self.assertEqual(
                    news.main(
                        [
                            "render",
                            "--db",
                            str(db),
                            "--out",
                            tmp,
                            "--date",
                            "2026-12-25",
                        ]
                    ),
                    0,
                )
            return [
                (Path(tmp) / n).read_text(encoding="utf-8")
                for n in ("news.json", "feed.xml", "index.html")
            ]

    def test_app_file_fits(self):
        rows = [
            row(
                url=f"https://www.eso.org/{n}/{'u' * 400}",
                title="é" * 400,
                author="a" * 200,
            )
            for n in range(1500)
        ]
        self.assertLessEqual(len(self.render(rows)[0].encode()), news.MAX_APP_BYTES)

    def test_files(self):
        text, atom, page = self.render(
            [
                row(object_id="cyg-x1", title="<script>x</script> & y"),
                row(object_id="m87-star", title="<script>x</script> & y"),
                row(url="https://evil.example/a", title="Outside"),
                row(
                    url="https://www.space.com/a", title="Headline", outlet="Space.com"
                ),
                row(url="https://user@www.eso.org/a", title="Outside, a name"),
                row(url="https://www.eso.org:8443/a", title="Outside, a port"),
                row(url="https://www.eso.org./a", title="Outside, a dot"),
                row(url="http://plain.eso.org/a", title="Plain"),
                row(url="https://www.esa.int/a", title="Linked only", outlet="ESA"),
            ]
        )
        feed = json.loads(text)
        self.assertEqual(feed["updated"], "2026-12-25")
        self.assertNotIn("Outside", text + atom + page)
        by_title = {i["title"]: i for i in feed["items"]}
        self.assertEqual(
            by_title["<script>x</script> & y"]["objects"], ["cygnus-x-1", "m87-star"]
        )
        self.assertEqual(by_title["Linked only"]["excerpt"], "")
        self.assertEqual(by_title["Headline"]["excerpt"], "")
        self.assertNotIn("<script", page)
        self.assertIn('id="obj-cygnus-x-1"', page)
        self.assertNotIn(" src=", page)
        self.assertEqual(
            len(ET.fromstring(atom).findall("{http://www.w3.org/2005/Atom}entry")),
            len(feed["items"]),
        )


@unittest.skipUnless(HAVE_FEEDPARSER, "feedparser is not installed")
class Update(unittest.TestCase):
    def test_adds_only_verified_and_keeps_history(self):
        good, bad = "https://www.eso.org/good", "https://www.eso.org/bad"
        with tempfile.TemporaryDirectory() as tmp:
            tmp = Path(tmp)
            (tmp / "eso.xml").write_text(
                rss(
                    ("A black hole", good, WORDS),
                    ("A black hole", good, WORDS),
                    (
                        "A pulsar",
                        bad,
                        "Not what the page says about this pulsar at all today",
                    ),
                    ("A quiet garden", "https://www.eso.org/g", WORDS),
                    ("A quasar elsewhere", "https://evil.example/q", WORDS),
                )
            )
            for url in (good, bad):
                name = hashlib.sha256(url.encode()).hexdigest()[:16] + ".html"
                (tmp / name).write_text(
                    f"<html><p>Intro. {WORDS.replace('w3', '<b>w3</b>', 1)}</p></html>"
                )
            db = tmp / "db.tsv"
            old = row(
                url="https://www.eso.org/old", title="Old\tnews", date="2019-01-01"
            )
            news.add_rows(db, [], [old])
            args = [
                "update",
                "--db",
                str(db),
                "--feeds-dir",
                str(tmp),
                "--pages-dir",
                str(tmp),
            ]
            for _ in range(2):
                with (
                    contextlib.redirect_stdout(io.StringIO()),
                    contextlib.redirect_stderr(io.StringIO()),
                ):
                    self.assertEqual(news.main(args), 0)
            rows = news.read_db(db)
            self.assertEqual(
                [r["url"] for r in rows], ["https://www.eso.org/old", good]
            )
            self.assertEqual(rows[0]["title"], "Old news")
            self.assertEqual(len(rows[1]["excerpt"].split()), news.MAX_WORDS)
            self.assertTrue(rows[1]["added"])


if __name__ == "__main__":
    unittest.main()

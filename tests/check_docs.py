"""Run with python3 tests/check_docs.py; standard library only, no build needed."""

from html.parser import HTMLParser
from pathlib import Path
import re
from urllib.parse import unquote, urlsplit


ROOT = Path(__file__).resolve().parents[1]


def check_link(source, target):
    url = urlsplit(target)
    if not url.scheme and not url.netloc and url.path:
        path = source.parent / unquote(url.path)
        assert path.exists(), f"{source.relative_to(ROOT)}: missing {target}"


class Diagram(HTMLParser):
    def __init__(self, path):
        super().__init__(convert_charrefs=True)
        self.path = path
        self.ids = set()
        self.svg = []
        self.current_svg = None

    def handle_starttag(self, tag, attrs):
        attrs = dict(attrs)
        if "id" in attrs:
            assert attrs["id"] not in self.ids, f"{self.path}: duplicate ID"
            self.ids.add(attrs["id"])
        for key in ("href", "src"):
            if key in attrs:
                check_link(self.path, attrs[key])
        if tag == "svg":
            self.current_svg = {"attrs": attrs, "labels": {}}
            self.svg.append(self.current_svg)
        if self.current_svg is not None and tag in ("title", "desc"):
            self.current_svg["labels"][tag] = attrs.get("id")

    def handle_endtag(self, tag):
        if tag == "svg":
            self.current_svg = None


def main():
    docs = ROOT / "docs"
    chapters = sorted(docs.glob("[0-9][0-9]-*.md"))
    assert len(chapters) == 6, "Expected six sequential documentation chapters"
    index = (docs / "README.md").read_text(encoding="utf-8")
    for number, chapter in enumerate(chapters, start=1):
        assert chapter.name.startswith(f"{number:02}-"), chapter
        assert f"]({chapter.name})" in index, f"Index does not link to {chapter.name}"
        assert "](README.md)" in chapter.read_text(encoding="utf-8"), chapter
    assert set(docs.glob("*.md")) == set(chapters + [docs / "README.md"]), (
        "Unexpected standalone document"
    )

    markdown = [ROOT / "README.md"] + sorted(docs.rglob("*.md"))
    markdown += sorted((ROOT / "data").rglob("README.md"))
    count = 0
    for path in markdown:
        if {"slides", "ref"} & set(path.relative_to(ROOT).parts):
            continue
        content = re.sub(r"```.*?```", "", path.read_text(encoding="utf-8"), flags=re.S)
        for target in re.findall(r"!?\[[^\]]*\]\(([^\s)]+)\)", content):
            check_link(path, target)
        count += 1
    diagrams = sorted((docs / "diagrams").rglob("*.html"))
    assert diagrams, "No current diagrams found"
    for path in diagrams:
        assert path.parent == docs / "diagrams", f"{path}: expected a flat diagram folder"
        owners = [chapter for chapter in chapters
                  if f"](diagrams/{path.name})" in chapter.read_text(encoding="utf-8")]
        assert owners, f"{path}: no chapter explains this diagram"
        html = path.read_text(encoding="utf-8")
        assert any(f'href="../{chapter.name}"' in html for chapter in owners), path
        parser = Diagram(path)
        parser.feed(html)
        assert parser.svg, f"{path}: expected at least one SVG"
        for svg in parser.svg:
            attrs, labels = svg["attrs"], svg["labels"]
            assert attrs.get("role") == "img", path
            title, desc = labels.get("title", ""), labels.get("desc", "")
            assert title.startswith(path.stem + "-") and title.endswith("-title"), path
            assert desc == title.removesuffix("-title") + "-desc", path
            assert attrs.get("aria-labelledby") == f"{title} {desc}", path
    print(f"OK: {count} Markdown files, {len(diagrams)} diagrams; local links and SVG labels")


if __name__ == "__main__":
    main()

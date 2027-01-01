#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (c) 2026 Dirk Reich (DO1XX)

"""Render SPEC.md to one self-contained HTML file with a title page.

Called by tools/render-spec.sh, which also prints the HTML to PDF. Needs
Python 3 only. The converter covers the Markdown that SPEC.md uses:
headings, paragraphs, nested lists, tables (also inside list items), fenced
code, inline code, bold, italics and links. References to sections (§9.4),
annexes (Annex B) and to the reference list ([RFC6716]) become links.

    tools/render_spec.py SPEC.md out.html
"""
import html
import re
import sys

# ---------------------------------------------------------------- inline

SECTION_IDS = {}   # "9.4" -> element id, "A" -> id of Annex A
REF_IDS = set()    # names of the reference list, without brackets


def slug(text):
    s = re.sub(r"[^a-z0-9]+", "-", text.lower()).strip("-")
    return s or "section"


def link_refs(t):
    """t is escaped text without code spans."""
    def sec(m):
        target = SECTION_IDS.get(m.group(1))
        return f'<a href="#{target}">{m.group(0)}</a>' if target else m.group(0)
    t = re.sub(r"§(\d+(?:\.\d+)*)", sec, t)

    def annex(m):
        target = SECTION_IDS.get(m.group(1))
        return f'<a href="#{target}">{m.group(0)}</a>' if target else m.group(0)
    t = re.sub(r"Annex ([A-Z])\b", annex, t)

    def ref(m):
        return f'<a href="#ref-{m.group(1)}">{m.group(0)}</a>' if m.group(1) in REF_IDS else m.group(0)
    return re.sub(r"\[([A-Za-z0-9.\-]+)\]", ref, t)


def inline(text, refs=True):
    # code spans are taken out first, so that bold may run across them
    codes = []

    def keep(m):
        codes.append("<code>" + html.escape(m.group(1), quote=False) + "</code>")
        return f"\x00{len(codes) - 1}\x00"
    t = re.sub(r"`([^`]*)`", keep, text)
    t = html.escape(t, quote=False)
    t = re.sub(r"\[([^\]]+)\]\((https?://[^)\s]+)\)", r'<a href="\2">\1</a>', t)
    t = re.sub(r'(?<!href=")(https?://[^\s<)]*[^\s<).,;:])', r'<a href="\1">\1</a>', t)
    t = re.sub(r"\*\*(.+?)\*\*", r"<b>\1</b>", t)
    t = re.sub(r"(?<![\w*])\*([^*\n]+?)\*(?![\w*])", r"<i>\1</i>", t)
    if refs:
        t = link_refs(t)
    return re.sub(r"\x00(\d+)\x00", lambda m: codes[int(m.group(1))], t)


# ---------------------------------------------------------------- blocks

LIST_RE = re.compile(r"^(\s*)([-*]|\d+\.)\s+(.*)$")
HEAD_RE = re.compile(r"^(#{1,4})\s+(.*)$")


def indent_of(line):
    return len(line) - len(line.lstrip(" "))


def split_row(line):
    cells, cur, code = [], "", False
    for ch in line.strip()[1:]:
        if ch == "`":
            code = not code
        if ch == "|" and not code:
            cells.append(cur.strip())
            cur = ""
        else:
            cur += ch
    return cells


def render_table(rows, in_refs):
    head, body = rows[0], rows[2:]
    out = ['<div class="t"><table>']
    if any(c for c in head):
        out.append("<tr>" + "".join(f"<th>{inline(c)}</th>" for c in head) + "</tr>")
    for r in body:
        cells = []
        for k, c in enumerate(r):
            m = re.fullmatch(r"\[([A-Za-z0-9.\-]+)\]", c) if (in_refs and k == 0) else None
            if m:
                cells.append(f'<td id="ref-{m.group(1)}" class="ref">{html.escape(c)}</td>')
            else:
                # short cells (byte ranges, numbers, names) stay on one line
                cls = ' class="nw"' if len(c) <= 14 else ""
                cells.append(f"<td{cls}>{inline(c)}</td>")
        out.append("<tr>" + "".join(cells) + "</tr>")
    out.append("</table></div>")
    return "\n".join(out)


def render_blocks(lines, state):
    """lines: list of strings without their common indentation."""
    out = []
    i = 0
    n = len(lines)
    while i < n:
        line = lines[i]
        if not line.strip() or line.lstrip().startswith("<!--"):
            i += 1
            continue
        m = HEAD_RE.match(line)
        if m:
            level, text = len(m.group(1)), m.group(2).strip()
            hid = state["ids"].pop(0)
            state["in_refs"] = text.startswith("16.")
            out.append(f'<h{level} id="{hid}">{inline(text, refs=False)}</h{level}>')
            i += 1
            continue
        if line.startswith("```"):
            j = i + 1
            while j < n and not lines[j].startswith("```"):
                j += 1
            out.append("<pre>" + html.escape("\n".join(lines[i + 1:j]), quote=False) + "</pre>")
            i = j + 1
            continue
        if line.lstrip().startswith("|") and indent_of(line) == 0:
            j = i
            rows = []
            while j < n and lines[j].lstrip().startswith("|"):
                rows.append(split_row(lines[j]))
                j += 1
            out.append(render_table(rows, state.get("in_refs")))
            i = j
            continue
        m = LIST_RE.match(line)
        if m and indent_of(line) == 0:
            ordered = m.group(2)[0].isdigit()
            tag = "ol" if ordered else "ul"
            items = []
            while i < n:
                m = LIST_RE.match(lines[i])
                if not (m and indent_of(lines[i]) == 0 and m.group(2)[0].isdigit() == ordered):
                    break
                start = m.group(2).rstrip(".")
                content_indent = len(lines[i]) - len(m.group(3))
                body = [m.group(3)]
                i += 1
                while i < n:
                    nxt = lines[i]
                    if not nxt.strip():
                        # a blank line stays in the item when indented text follows
                        k = i
                        while k < n and not lines[k].strip():
                            k += 1
                        if k < n and indent_of(lines[k]) >= min(content_indent, 2):
                            body.append("")
                            i += 1
                            continue
                        break
                    if indent_of(nxt) == 0:
                        break
                    body.append(nxt[min(indent_of(nxt), content_indent):])
                    i += 1
                items.append((start, body))
                while i < n and not lines[i].strip():
                    i += 1
            first = items[0][0]
            attr = f' start="{first}"' if ordered and first != "1" else ""
            out.append(f"<{tag}{attr}>")
            for _, body in items:
                inner = render_blocks(body, state)
                # a list item of one paragraph needs no <p>
                if inner.count("<p>") == 1 and inner.startswith("<p>") and inner.endswith("</p>"):
                    inner = inner[3:-4]
                out.append(f"<li>{inner}</li>")
            out.append(f"</{tag}>")
            continue
        # paragraph: up to a blank line or the start of another block
        j = i
        para = []
        while j < n and lines[j].strip():
            if j > i and (HEAD_RE.match(lines[j]) or lines[j].startswith("```")
                          or lines[j].lstrip().startswith("|")
                          or (LIST_RE.match(lines[j]) and indent_of(lines[j]) == 0)):
                break
            para.append(lines[j].strip())
            j += 1
        out.append("<p>" + inline(" ".join(para)) + "</p>")
        i = j
    return "\n".join(out)


# ---------------------------------------------------------------- document

CSS = """
:root{--bg:#000;--fg:#e8e8e8;--dim:#bdbdbd;--line:#222;--acc:#34d399;--code:rgba(52,211,153,.15);--pre:#0c0c0c}
*{box-sizing:border-box}
body{margin:0;background:var(--bg);color:var(--fg);font:14px/1.65 "JetBrains Mono",ui-monospace,Menlo,Consolas,monospace}
main{max-width:900px;margin:0 auto;padding:16px 16px 80px}
a{color:var(--acc);text-decoration:none}a:hover{text-decoration:underline}
h1{font-size:22px;letter-spacing:.06em}
h2{font-size:13px;letter-spacing:.14em;text-transform:uppercase;color:var(--acc);margin:44px 0 12px;padding-bottom:6px;border-bottom:1px solid var(--line)}
h3{font-size:14px;color:#fff;margin:28px 0 6px}h4{font-size:13px;color:#fff}
p,li{color:var(--dim)}b{color:#fff}
li{margin:4px 0}ul,ol{padding-left:22px}
code{background:var(--code);padding:0 4px;border-radius:3px;font-size:12px;overflow-wrap:anywhere}
pre{background:var(--pre);border:1px solid var(--line);border-radius:4px;padding:10px 12px;font-size:12px;overflow-x:auto;line-height:1.4}
.t{overflow-x:auto}
table{border-collapse:collapse;font-size:12px;margin:10px 0}
th,td{border:1px solid var(--line);padding:4px 8px;text-align:left;vertical-align:top;color:var(--dim)}
th{color:var(--acc);font-weight:400}td.nw{white-space:nowrap}td.ref{white-space:nowrap;color:#fff}
.title{border:1px solid var(--line);border-radius:4px;padding:28px 22px;margin:18px 0}
.title .name{font-size:44px;letter-spacing:.12em;color:#fff;line-height:1.1}
.title .sub{font-size:15px;color:var(--acc);letter-spacing:.08em;margin:8px 0 22px}
.title .ver{font-size:15px;color:#fff}
.title p{font-size:12px;margin:10px 0 0}
nav{border:1px solid var(--line);border-radius:4px;padding:10px 14px;margin:18px 0;font-size:13px}
nav a{display:block}nav a.l3{padding-left:22px;font-size:12px;color:var(--dim)}
nav .nh{color:var(--acc);letter-spacing:.14em;text-transform:uppercase;font-size:12px;margin-bottom:6px}
@page{size:A4;margin:18mm 16mm 20mm 16mm;@bottom-center{content:counter(page);font:8pt Menlo,monospace;color:#555}}
@page :first{@bottom-center{content:""}}
@media print{
 :root{--bg:#fff;--fg:#000;--dim:#111;--line:#999;--acc:#047857;--code:#eef5f1;--pre:#f5f5f5}
 body{font-size:8.6pt;line-height:1.5}
 main{max-width:none;padding:0}
 h1{display:none}
 h2{font-size:10pt;margin:22pt 0 8pt;break-after:avoid}
 h3{font-size:9.4pt;color:#000;margin:14pt 0 4pt;break-after:avoid}h4{color:#000}
 b{color:#000}a{color:inherit}nav a{color:#000}
 code{font-size:8pt;padding:0 2px}pre{font-size:8pt}
 table{font-size:7.6pt;width:auto;max-width:100%}th,td{padding:2pt 4pt}td.ref{color:#000}
 tr{break-inside:avoid}tr:first-child{break-after:avoid}p{orphans:3;widows:3}
 .t{overflow:visible}
 .title{border:0;padding:0;margin:0;height:247mm;display:flex;flex-direction:column;break-after:page}
 .title .name{font-size:54pt;color:#000;margin-top:58mm}
 .title .sub{font-size:13pt;margin:6pt 0 30pt}
 .title .ver{font-size:13pt;color:#000}
 .title .legal{margin-top:auto}
 .title p{font-size:8.6pt}
 nav{border:0;padding:0;break-after:page;column-count:2;column-gap:14mm}nav .nh{column-span:all}nav a{break-inside:avoid}nav a.l3{color:#333}
 section.annex{break-before:page}
}
"""


def main():
    src, dst = sys.argv[1], sys.argv[2]
    text = open(src, encoding="utf-8").read()
    lines = text.split("\n")

    # title and front matter: everything before the first "## "
    first_h2 = next(i for i, l in enumerate(lines) if l.startswith("## "))
    front = [l for l in lines[:first_h2] if not l.lstrip().startswith("<!--")]
    title = next(l[2:].strip() for l in front if l.startswith("# "))
    front_paras = [p.replace("\n", " ").strip()
                   for p in "\n".join(l for l in front if not l.startswith("# ")).split("\n\n") if p.strip()]
    name, _, sub = title.partition(" — ")
    m = re.match(r"Version (.+?), (\d{4}-\d{2}-\d{2})\.\s*(.*)", front_paras[0])
    version, date, status = (m.group(1), m.group(2), m.group(3)) if m else ("", "", front_paras[0])
    author = re.search(r"Copyright © \d{4} ([^.]+)\.", " ".join(front_paras))
    author = author.group(1) if author else ""
    # the abstract is the last paragraph of the front matter; the ones between are legal notices
    abstract, legal = front_paras[-1], front_paras[1:-1]

    body = lines[first_h2:]

    # section ids, table of contents, reference names (first pass)
    ids, toc, used = [], [], set()
    in_code = False
    for l in body:
        if l.startswith("```"):
            in_code = not in_code
        m = HEAD_RE.match(l) if not in_code else None
        if not m:
            r = re.match(r"^\| \[([A-Za-z0-9.\-]+)\] \|", l)
            if r:
                REF_IDS.add(r.group(1))
            continue
        level, t = len(m.group(1)), m.group(2).strip()
        num = re.match(r"(\d+(?:\.\d+)*)\.? ", t)
        ann = re.match(r"Annex ([A-Z])\b", t)
        hid = ("s" + num.group(1).replace(".", "-")) if num else ("annex-" + ann.group(1).lower()) if ann else slug(t)
        while hid in used:
            hid += "-x"
        used.add(hid)
        ids.append(hid)
        if num:
            SECTION_IDS[num.group(1)] = hid
        if ann:
            SECTION_IDS[ann.group(1)] = hid
        if level == 2 or (level == 3 and num):
            toc.append((level, hid, t))

    state = {"ids": ids, "in_refs": False}
    # annexes start on a new page in print: wrap them in sections
    chunks, cur = [], []
    for l in body:
        if l.startswith("## Annex ") and cur:
            chunks.append(cur)
            cur = []
        cur.append(l)
    chunks.append(cur)
    parts = []
    for c in chunks:
        h = render_blocks(c, state)
        parts.append(f'<section class="annex">\n{h}\n</section>' if c[0].startswith("## Annex ") else h)

    nav = ['<nav><div class="nh">Contents</div>']
    for level, hid, t in toc:
        cls = ' class="l3"' if level == 3 else ""
        nav.append(f'<a{cls} href="#{hid}">{inline(t, refs=False)}</a>')
    nav.append("</nav>")

    e = html.escape
    title_block = "\n".join([
        '<div class="title">',
        f'<div class="name">{e(name)}</div>',
        f'<div class="sub">{e(sub)}</div>',
        f'<div class="ver">Version {e(version)}</div>',
        f'<div class="ver">{e(date)}</div>',
        f'<div class="ver">{e(author)}</div>',
        f"<p>{inline(status)}</p>",
        f"<p>{inline(abstract)}</p>",
        '<div class="legal">',
        "\n".join(f"<p>{inline(p)}</p>" for p in legal),
        "</div>",
        "</div>",
    ])

    doc = "\n".join([
        '<!doctype html><html lang="en"><meta charset="utf-8">',
        '<meta name="viewport" content="width=device-width,initial-scale=1">',
        f"<title>{e(name)} — {e(sub)}, version {e(version)}</title>",
        f"<style>{CSS}</style>",
        "<main>",
        f"<h1>{e(title)}</h1>",
        title_block,
        "\n".join(nav),
        "\n".join(parts),
        "</main></html>",
    ])
    open(dst, "w", encoding="utf-8").write(doc + "\n")
    print(f"{dst}: {len(toc)} entries in the contents, {len(doc) // 1024} kB")


if __name__ == "__main__":
    main()

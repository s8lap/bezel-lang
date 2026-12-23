#!/usr/bin/env python3
"""build_book.py — build the Bezel documentation site (mdBook) from docs/.

The normative documents stay single Markdown files (every docs tool edits and
checks them in that form). This script splits each one into pages for mdBook:

  - one page per top-level (`##`) section. A section longer than SPLIT_WORDS
    words is split again at its subsections, and a subsection that is still
    longer at its own; the section's page keeps the text before the first
    subsection and lists the pages below it;
  - one page per changelog revision, newest first, under one page per ten
    revisions, with an overview page that lists what each revision changed.

A long page starts with a generated, folded list of its headings (or, where it
has few, of the titles its paragraphs open with). The script rewrites every
internal link so it resolves on the split site:

  - `#anchor` and `Bezel_*.md#anchor` links go to the page that holds the
    anchor — an explicit `<a id="…">` or a heading's GitHub-style slug (the
    slug is pinned with an explicit id where mdBook would derive another);
  - links to other repository files (proposals, research, tests, src) go to
    the file on GitHub (REPO_URL).

Each document's folder also gets an anchors.json (anchor -> page). A link from
outside to an anchor that a split has moved to another page is forwarded by
theme/bezel-anchors.js.

Usage:
  scripts/build_book.py              split into build/book/src and run `mdbook build`
                                     (site in build/book/html)
  scripts/build_book.py --check      split into a scratch dir and verify links only;
                                     no mdbook needed (run by scripts/check_docs.sh)
  scripts/build_book.py --out DIR    split into DIR (DIR/src, DIR/book.toml)
  scripts/build_book.py --no-mdbook  split only

--check fails when a link that resolves in the single-file document does not
resolve on the split site (the split itself broke it). Links already broken
in the source are counted and reported, not failed: the source-level anchor
check of check_docs.sh owns those.
"""
import json
import os
import re
import shutil
import subprocess
import sys
import tempfile

ROOT = subprocess.run(['git', 'rev-parse', '--show-toplevel'], capture_output=True,
                      text=True).stdout.strip() or os.getcwd()
DOCS = os.path.join(ROOT, 'docs')
BOOK_CFG = os.path.join(DOCS, 'book')          # book.toml, theme/, intro pages
REPO_URL = 'https://github.com/s8lap/bezel-lang/blob/main/'

# (file, slug, title, how to split)
DOCUMENTS = [
    ('Bezel_Tour.md', 'tour', 'A Tour of Bezel', 'h2'),
    ('Bezel_Language_Spec.md', 'spec', 'Language Specification', 'h2'),
    ('Bezel_Standard_Library.md', 'stdlib', 'Standard Library', 'h2'),
    ('Bezel_Guide_01_Memory_and_Ownership.md', 'guide-01', 'Memory and Ownership', 'h2'),
    ('Bezel_Guide_02_Errors_and_Nullability.md', 'guide-02', 'Errors and Nullability', 'h2'),
    ('Bezel_Guide_03_Modeling_Data.md', 'guide-03', 'Modeling Data', 'h2'),
    ('Bezel_Guide_04_Concurrency.md', 'guide-04', 'Concurrency', 'h2'),
    ('Bezel_Guide_05_Collections_and_Iteration.md', 'guide-05', 'Collections and Iteration', 'h2'),
    ('Bezel_Guide_06_Contracts_and_Purity.md', 'guide-06', 'Contracts and Purity', 'h2'),
    ('Bezel_Guide_07_Style.md', 'guide-07', 'Style', 'h2'),
    ('Bezel_For_Code_Generation.md', 'writing', 'Writing Reference', 'h2'),
    ('Bezel_Design_Rationale.md', 'rationale', 'Design Rationale', 'h2'),
    ('Bezel_Changelog.md', 'changelog', 'Changelog', 'revisions'),
]
PARTS = [('Start here', ['tour']),
         ('Guides', ['guide-01', 'guide-02', 'guide-03', 'guide-04', 'guide-05', 'guide-06',
                     'guide-07']),
         ('Reference', ['spec', 'stdlib', 'writing']),
         ('Background', ['rationale', 'changelog'])]

# Chapters listed under a heading of their own in the sidebar.
GROUP = ('Ownership (the rules of §28)', re.compile(r'(3[6-9]|4[01])\. '))
SPLIT_WORDS = 6000              # a longer section is split at its subsections
TOC_WORDS = 1500                # a longer page starts with a list of its headings

FENCE = re.compile(r'^(```|~~~)')
HEADING = re.compile(r'^(#{1,6})\s+(.*?)\s*#*\s*$')
ANCHOR = re.compile(r'<a\s+id="([^"]+)"\s*>\s*</a>')
LINK = re.compile(r'(?<!!)(\[(?:[^\[\]]|\[[^\]]*\])*\]\()([^)\s]+)(\))')


def gh_slug(text):
    """GitHub's heading slug: lowercase; drop everything but letters, digits,
    spaces, hyphens and underscores; spaces become hyphens."""
    t = re.sub(r'<[^>]+>', '', text)
    t = re.sub(r'\[([^\]]*)\]\([^)]*\)', r'\1', t)
    t = t.replace('`', '').strip().lower()
    t = ''.join(ch for ch in t if ch.isalnum() or ch in ' -_')
    return t.replace(' ', '-')


def split_lines(text):
    """Yield (line, in_code) for each line."""
    in_code = False
    for line in text.split('\n'):
        if FENCE.match(line):
            yield line, True
            in_code = not in_code
            continue
        yield line, in_code


def page_slug(n, title):
    s = gh_slug(title)[:60].strip('-') or 'section'
    return f'{n:02d}-{s}'


REVISION = re.compile(r'^(?:Standard library .* changelog$|v0\.\d+)')


def revision_of(title):
    """The revision a changelog entry brought: 370 for `v0.370 changelog (v0.369 → v0.370)`."""
    m = re.findall(r'v0\.(\d+)', title)
    if not m:
        return 1                                # the early standard-library history
    return int(m[0] if '(' in title else m[-1])


def plain(title):
    return re.sub(r'`', '', re.sub(r'\[([^\]]*)\]\([^)]*\)', r'\1', title))


class Page:
    def __init__(self, doc, slug, title, depth=1):
        self.doc, self.slug, self.title, self.depth = doc, slug, title, depth
        self.lines = []
        self.anchors = set()
        self.toc = []             # (level, text, anchor) of the headings below the page's own
        self.leads = []           # (text, anchor) of the titles that paragraphs open with
        self.children = []

    @property
    def path(self):
        return f'{self.doc}/{self.slug}.md'

    def words(self):
        return sum(len(x.split()) for x in self.lines)


def page_starts(lines, mode):
    """{line index: depth} of the headings that start a page (depth 1 is `##`,
    or a revision in the changelog)."""
    heads = [(i, len(h.group(1)), h.group(2)) for i, (line, in_code) in enumerate(lines)
             if not in_code and (h := HEADING.match(line))]
    if mode == 'revisions':
        return {i: 1 for i, level, title in heads if level == 3 and REVISION.match(title)}
    starts = {}

    def split(lo, hi, level):
        here = [i for i, lv, _ in heads if lv == level and lo <= i < hi]
        for i, end in zip(here, here[1:] + [hi]):
            starts[i] = level - 1
            if sum(len(line.split()) for line, _ in lines[i:end]) > SPLIT_WORDS:
                split(i + 1, end, level + 1)
    split(0, len(lines), 2)
    return starts


def split_document(fname, dslug, dtitle, mode):
    text = open(os.path.join(DOCS, fname), encoding='utf-8').read()
    pages = []
    intro = Page(dslug, 'index', dtitle, 0)
    cur = intro
    pages.append(cur)
    seen_gh = {}                      # GitHub de-duplicates slugs per document
    pending_ids = []                  # <a id> lines just above a heading
    lines = list(split_lines(text))
    starts = page_starts(lines, mode)
    shift = 1                         # the page's top heading becomes level 1
    slugs = set()
    n = 0
    blank = True
    for idx, (line, in_code) in enumerate(lines):
        h = None if in_code else HEADING.match(line)
        if not in_code and ANCHOR.fullmatch(line.strip() or ' '):
            pending_ids.append(line)
            continue
        if h:
            level, title = len(h.group(1)), h.group(2)
            if idx in starts:
                depth = starts[idx]
                ptitle = plain(title)
                if mode == 'revisions':
                    rev = revision_of(title)
                    ptitle = f'v0.{rev}' if title.startswith('v0') else title
                    slug = gh_slug(ptitle.replace('.', '-'))
                    shift = 2
                elif depth == 1:
                    n += 1
                    slug = page_slug(n, ptitle)
                    shift = 1
                else:
                    slug = gh_slug(re.sub(r'(?<=\d)\.(?=\d)', '-', ptitle))[:70].strip('-')
                    shift = level - 1
                base, k = slug, 1
                while slug in slugs:
                    k += 1
                    slug = f'{base}-{k}'
                slugs.add(slug)
                cur = Page(dslug, slug, ptitle, depth)
                pages.append(cur)
            base = gh_slug(title)
            k = seen_gh.get(base, 0)
            seen_gh[base] = k + 1
            gid = base if k == 0 else f'{base}-{k}'
            newlevel = max(1, level - shift)
            cur.lines.extend(pending_ids)
            explicit = set()
            for pl in pending_ids:
                explicit.update(ANCHOR.findall(pl))
            cur.anchors.update(explicit)
            pending_ids = []
            # pin the GitHub-style slug, which the documents' own links use;
            # mdBook derives heading ids per page and would number repeats
            # differently
            if gid not in explicit:
                cur.lines.append(f'<a id="{gid}"></a>')
            cur.anchors.add(gid)
            cur.lines.append('#' * newlevel + ' ' + title)
            if idx in starts:
                cur.head = len(cur.lines)
            elif cur is not intro:
                cur.toc.append((newlevel, plain(title), gid))
            blank = True
            continue
        lead = None
        if not in_code and blank and cur is not intro:
            m = re.match(r'\*\*(.+?)\*\*', line)
            lead = m and plain(m.group(1)).strip().rstrip('.')
        if lead:
            ids = [a for pl in pending_ids for a in ANCHOR.findall(pl)]
            if not ids:
                ids = ['p-' + (gh_slug(lead)[:60].strip('-') or 'title')]
                while ids[0] in cur.anchors:
                    ids[0] += '-x'
                cur.lines.append(f'<a id="{ids[0]}"></a>')
                cur.anchors.add(ids[0])
            cur.leads.append((lead, ids[-1]))
        if pending_ids:
            cur.lines.extend(pending_ids)
            for pl in pending_ids:
                cur.anchors.update(ANCHOR.findall(pl))
            pending_ids = []
        if not in_code:
            cur.anchors.update(ANCHOR.findall(line))
        cur.lines.append(line)
        blank = not in_code and not line.strip()
    cur.lines.extend(pending_ids)
    for pl in pending_ids:
        cur.anchors.update(ANCHOR.findall(pl))
    if mode == 'revisions':
        return arrange_revisions(pages, dslug)
    for i, p in enumerate(pages):
        if i:
            p.children = [q for q in below(pages, i) if q.depth == p.depth + 1]
    for p in pages:
        add_navigation(p)
    return pages


def below(pages, i):
    """The pages under pages[i]."""
    for q in pages[i + 1:]:
        if q.depth <= pages[i].depth:
            return
        yield q


def md_text(s):
    return re.sub(r'([\[\]<>*_`])', r'\\\1', s)


def add_navigation(p):
    """A list of the pages below, at the end of a split section's own text, and
    a folded list of the headings at the top of a long page."""
    if p.slug == 'index':
        return
    if p.children:
        p.lines += ['', '**In this section**', '']
        p.lines += [f'- [{md_text(q.title)}]({q.slug}.md)' for q in p.children]
    items = [(lv, s, a) for lv, s, a in p.toc if lv <= 3]
    if len(items) < 3:
        items = [(2, s, a) for s, a in p.leads]
    if len(items) >= 3 and p.words() > TOC_WORDS:
        toc = ['', '<details class="page-contents"><summary>On this page</summary>', '']
        toc += ['  ' * (lv - 2) + f'- [{md_text(s)}](#{a})' for lv, s, a in items]
        p.lines[p.head:p.head] = toc + ['', '</details>', '']


def revision_summaries():
    """docs/book/changelog-summaries.tsv: page name -> one line, for the entries
    whose own titles do not say what changed."""
    path = os.path.join(BOOK_CFG, 'changelog-summaries.tsv')
    rows = [x.split('\t') for x in open(path, encoding='utf-8').read().split('\n')
            if x and not x.startswith('#')]
    return dict(rows)


def revision_summary(p, written):
    """(date, one line) of a changelog entry: the written summary, else the
    dated titles that its paragraphs open with (every entry since v0.365)."""
    date = re.search(r'\((20\d\d-\d\d-\d\d)', '\n'.join(p.lines))
    date = date.group(1) if date else ''
    if p.slug in written:
        return date, written[p.slug]
    dated = [s.split(' (20')[0].strip(' .') for s, _ in p.leads if re.search(r'\(20\d\d-', s)]
    return date, '; '.join([md_text(s) for s in dated[:3]]
                           + ([f'and {len(dated) - 3} more'] if len(dated) > 3 else []))


def arrange_revisions(pages, dslug):
    """Newest first, ten revisions to a group, and the overview."""
    intro, revs = pages[0], pages[1:]
    groups = {}
    for p in revs:
        d = 0 if not p.title.startswith('v0.') else int(p.title[3:]) // 10
        groups.setdefault(d, []).append(p)
    out = [intro]
    intro.lines += ['', '<a id="revisions"></a>', '## Revisions', '',
                    'Newest first here, unlike the document itself. Each revision has its own page.', '']
    written = revision_summaries()
    newest = max(int(p.title[3:]) for p in revs if p.title.startswith('v0.'))
    for d in sorted(groups, reverse=True):
        n = d + (1 if d < 15 else 3)            # the addresses these pages were published at
        lo, hi = max(1, d * 10), d * 10 + 9
        g = Page(dslug, page_slug(n, f'v0.{lo}–v0.{hi}'), f'v0.{lo}–v0.{min(hi, newest)}')
        g.lines = [f'# {g.title}', '']
        intro.lines += [f'### [{g.title}]({g.slug}.md)', '']
        out.append(g)
        for p in reversed(groups[d]):
            p.depth = 2
            date, line = revision_summary(p, written)
            row = (f'- [**{p.title}**]({p.slug}.md)' + (f' ({date})' if date else '')
                   + (f': {line}' if line else ''))
            g.lines.append(row)
            intro.lines.append(row)
            add_navigation(p)
            out.append(p)
        intro.lines.append('')
    return out


def build(out, check):
    pages_by_doc = {}
    for fname, dslug, dtitle, mode in DOCUMENTS:
        pages_by_doc[fname] = split_document(fname, dslug, dtitle, mode)
    # anchor -> page, per document
    where = {fname: {} for fname in pages_by_doc}
    for fname, pages in pages_by_doc.items():
        for p in pages:
            for a in p.anchors:
                where[fname].setdefault(a, p)
    made = {p.path for pages in pages_by_doc.values() for p in pages}
    doc_files = {f for f, *_ in DOCUMENTS}
    stats = {'links': 0, 'external': 0, 'repo': 0, 'broken_split': [], 'broken_source': 0}

    def rewrite(fname, page):
        out_lines = []
        for line, in_code in split_lines('\n'.join(page.lines)):
            if in_code:
                out_lines.append(line)
                continue

            def fix(m):
                tgt = m.group(2)
                if re.match(r'(https?:|mailto:)', tgt):
                    stats['external'] += 1
                    return m.group(0)
                stats['links'] += 1
                path, _, frag = tgt.partition('#')
                if path and not frag and f'{page.doc}/{path}' in made:
                    return m.group(0)               # a link add_navigation made
                if not path:
                    target_doc = fname
                else:
                    norm = os.path.normpath(os.path.join('docs', path))
                    if norm.startswith('docs/') and os.path.basename(norm) in doc_files \
                            and os.path.dirname(norm) == 'docs':
                        target_doc = os.path.basename(norm)
                    else:
                        stats['repo'] += 1
                        url = REPO_URL + norm + ('#' + frag if frag else '')
                        return m.group(1) + url + m.group(3)
                if not frag:
                    dest = pages_by_doc[target_doc][0]
                    return m.group(1) + os.path.relpath(dest.path, page.doc) + m.group(3)
                dest = where[target_doc].get(frag)
                if dest is None:
                    stats['broken_source'] += 1
                    dest = pages_by_doc[target_doc][0]
                    return m.group(1) + os.path.relpath(dest.path, page.doc) + m.group(3)
                if dest is page:
                    return m.group(1) + '#' + frag + m.group(3)
                return m.group(1) + os.path.relpath(dest.path, page.doc) + '#' + frag + m.group(3)

            out_lines.append(LINK.sub(fix, line))
        return '\n'.join(out_lines).rstrip() + '\n'

    src = os.path.join(out, 'src')
    if os.path.exists(src):
        shutil.rmtree(src)
    os.makedirs(src)
    summary = ['# Summary', '', '[Introduction](README.md)', '']
    for part, slugs in PARTS:
        summary.append(f'# {part}')
        summary.append('')
        for fname, dslug, dtitle, mode in DOCUMENTS:
            if dslug not in slugs:
                continue
            pages = pages_by_doc[fname]
            os.makedirs(os.path.join(src, dslug), exist_ok=True)
            summary.append(f'- [{dtitle}]({pages[0].path})')
            grouped = None
            for p in pages:
                body = rewrite(fname, p)
                if p.slug == 'index' and not re.match(r'(?:<a id=[^\n]*\n|\s)*# ', body):
                    body = f'# {dtitle}\n\n' + body
                open(os.path.join(src, p.path), 'w', encoding='utf-8').write(body)
                if p.slug != 'index':
                    title = p.title.replace('[', '(').replace(']', ')')
                    if p.depth == 1:
                        inside = dslug == 'spec' and GROUP[1].match(title)
                        if inside and not grouped:
                            summary.append(f'  - [{GROUP[0]}]()')
                        grouped = inside
                    summary.append('  ' * (p.depth + bool(grouped)) + f'- [{title}]({p.path})')
            json.dump({a: p.slug for p in reversed(pages) for a in sorted(p.anchors)},
                      open(os.path.join(src, dslug, 'anchors.json'), 'w', encoding='utf-8'))
        summary.append('')
    open(os.path.join(src, 'SUMMARY.md'), 'w', encoding='utf-8').write('\n'.join(summary))
    shutil.copy(os.path.join(BOOK_CFG, 'README.md'), os.path.join(src, 'README.md'))
    for f in ('book.toml',):
        shutil.copy(os.path.join(BOOK_CFG, f), os.path.join(out, f))
    theme = os.path.join(out, 'theme')
    if os.path.exists(theme):
        shutil.rmtree(theme)
    shutil.copytree(os.path.join(BOOK_CFG, 'theme'), theme)

    # verify: every in-site link points at an existing page and anchor
    ids_by_page = {}
    for fname, pages in pages_by_doc.items():
        for p in pages:
            body = open(os.path.join(src, p.path), encoding='utf-8').read()
            ids = {a for line, in_code in split_lines(body) if not in_code
                   for a in ANCHOR.findall(line)}
            ids_by_page[p.path] = (body, ids)
    for path, (body, ids) in ids_by_page.items():
        for line, in_code in split_lines(body):
            if in_code:
                continue
            for m in LINK.finditer(line):
                tgt = m.group(2)
                if re.match(r'(https?:|mailto:)', tgt):
                    continue
                p, _, frag = tgt.partition('#')
                dest = os.path.normpath(os.path.join(os.path.dirname(path), p)) if p else path
                if dest not in ids_by_page:
                    stats['broken_split'].append(f'{path}: {tgt} (no such page)')
                elif frag and frag not in ids_by_page[dest][1]:
                    stats['broken_split'].append(f'{path}: {tgt} (no such anchor)')
    npages = sum(len(p) for p in pages_by_doc.values())
    biggest = max(os.path.getsize(os.path.join(src, p)) for p in ids_by_page)
    return stats, npages, biggest


def main():
    args = sys.argv[1:]
    check = '--check' in args
    out = None
    if '--out' in args:
        out = args[args.index('--out') + 1]
    tmp = None
    if out is None:
        if check:
            base = '/var/tmp/bezel-scratch' if os.path.isdir('/var/tmp') else None
            if base:
                os.makedirs(base, exist_ok=True)
            tmp = tempfile.mkdtemp(prefix='book.', dir=base)
            out = tmp
        else:
            out = os.path.join(ROOT, 'build', 'book')
    os.makedirs(out, exist_ok=True)
    stats, npages, biggest = build(out, check)
    bad = stats['broken_split']
    if tmp:
        shutil.rmtree(tmp, ignore_errors=True)
    if bad:
        print(f'BOOK: {len(bad)} link(s) the split broke (they resolve in the single-file document):')
        print('\n'.join('  ' + b for b in bad[:40]))
        sys.exit(1)
    summary = (f'{npages} pages, largest {biggest // 1024} KiB; {stats["links"]} internal links resolved, '
               f'{stats["repo"]} pointed at repository files, '
               f'{stats["broken_source"]} already unresolved in the source')
    if check:
        print(f'BOOK: clean ({summary})')
        return
    print(f'split: {summary}')
    if '--no-mdbook' in args:
        return
    if not shutil.which('mdbook'):
        sys.exit('build_book: mdbook not found (cargo install mdbook --version 0.4.52 --locked)')
    r = subprocess.run(['mdbook', 'build', out])
    if r.returncode:
        sys.exit(r.returncode)
    print(f'site: {os.path.join(out, "html")}')


if __name__ == '__main__':
    main()

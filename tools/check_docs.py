"""Check local documentation targets, explicit anchors and source paths without external requests."""
from pathlib import Path
import re
import sys
from urllib.parse import urlsplit, unquote

ROOT = Path(__file__).resolve().parents[1]
SOURCES = [*ROOT.glob('*.md'), *ROOT.glob('*.html'), *ROOT.glob('docs/**/*.md'), *ROOT.glob('docs/**/*.html')]
PREFIX = '/Archibald02/Vega-C-Novikov/blob/main/'
invalid = []
total = 0
for file in sorted(SOURCES):
    body = file.read_text(encoding='utf-8-sig')
    targets = re.findall(r'\]\(([^\s)]+)\)', body) if file.suffix == '.md' else []
    targets += re.findall(r'\b(?:href|src|poster)="([^"]+)"', body)
    for href in targets:
        url = urlsplit(href)
        if url.netloc == 'github.com' and url.path.startswith(PREFIX):
            path = ROOT / unquote(url.path[len(PREFIX):])
        elif url.scheme or url.netloc:
            continue
        else:
            path = file.parent / unquote(url.path) if url.path else file
        total += 1
        if not path.resolve().is_relative_to(ROOT) or not path.exists():
            invalid.append((file, href))
        elif url.fragment and path.is_file() and path.suffix in {'.html', '.md'}:
            text = path.read_text(encoding='utf-8-sig')
            if re.search(r'(?:name|id)=["\x27]' + re.escape(unquote(url.fragment)) + r'["\x27]', text):
                continue
            ids = {re.sub(r'[^\w -]', '', t.lower()).strip().replace(' ', '-')
                   for t in re.findall(r'^#+\s+(.+)$', text, flags=re.MULTILINE)}
            if unquote(url.fragment) not in ids:
                invalid.append((file, href))
print(f'Checked {total} internal documentation links in {len(SOURCES)} documents')
for path, href in invalid:
    print(path.relative_to(ROOT), href)
sys.exit(int(bool(invalid)))

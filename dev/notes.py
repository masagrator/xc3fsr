#!/usr/bin/env python3
# Reference 61.1
import io, os, re, sys, tokenize

ROOT = os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..'))
DOC = os.path.join(ROOT, 'dev', 'SOURCE_NOTES.md')
REF_RE = re.compile(r'Reference (\d+)\.(\d+)')


def files():
    out = []
    for d in ('source/program', 'source/debug'):
        for f in sorted(os.listdir(os.path.join(ROOT, d))):
            if f.endswith(('.cpp', '.hpp', '.inc')):
                out.append(d + '/' + f)
    out += ['tools/' + f for f in sorted(os.listdir(os.path.join(ROOT, 'tools'))) if f.endswith('.py')]
    out += ['dev/' + f for f in sorted(os.listdir(os.path.join(ROOT, 'dev'))) if f.endswith('.py')]
    return out


# Reference 61.2
def cpp_comments(src):
    """[(start, end, kind)] kind 'line' (// to end of line, newline excluded) or 'block'"""
    out, i, n = [], 0, len(src)
    while i < n:
        c = src[i]
        if c == '/' and src.startswith('//', i):
            j = src.find('\n', i)
            j = n if j < 0 else j
            out.append((i, j, 'line')); i = j
        elif c == '/' and src.startswith('/*', i):
            j = src.index('*/', i + 2) + 2
            out.append((i, j, 'block')); i = j
        elif c == 'R' and src.startswith('R"', i) and (i == 0 or not (src[i - 1].isalnum() or src[i - 1] == '_')):
            k = src.index('(', i)
            delim = src[i + 2:k]
            i = src.index(')' + delim + '"', k) + len(delim) + 2
        elif c == '"':
            i += 1
            while src[i] != '"':
                i += 2 if src[i] == '\\' else 1
            i += 1
        elif c == "'":
            k = i - 1   # Reference 61.3
            while k >= 0 and (src[k].isalnum() or src[k] in "'._"):
                k -= 1
            if k + 1 < i and src[k + 1].isdigit():
                i += 1; continue
            i += 1
            while src[i] != "'":
                i += 2 if src[i] == '\\' else 1
            i += 1
        else:
            i += 1
    return out


def comment_body_cpp(text, kind):
    if kind == 'line':
        t = text[2:]
        return t[1:] if t.startswith(' ') else t
    t = text[2:-2]
    lines = t.split('\n')
    lines = [re.sub(r'^\s*\* ?', '', l) if k else l.strip() for k, l in enumerate(lines)]
    return '\n'.join(l.rstrip() for l in lines).strip('\n')


def process_cpp(src, chapter):
    """returns (new source, [(n, anchor, text)])"""
    lines = src.split('\n')
    starts = [0]
    for l in lines[:-1]:
        starts.append(starts[-1] + len(l) + 1)
    def line_of(pos):
        lo, hi = 0, len(starts) - 1
        while lo < hi:
            mid = (lo + hi + 1) // 2
            if starts[mid] <= pos: lo = mid
            else: hi = mid - 1
        return lo
    items = []   # Reference 61.4
    for s, e, kind in cpp_comments(src):
        ls, le = line_of(s), line_of(e - 1 if e > s else s)
        before = src[starts[ls]:s]
        after = src[e:starts[le] + len(lines[le])]
        full = before.strip() == '' and after.strip() in ('', '\\')
        items.append([ls, le, s, e, kind, full])
    # Reference 61.5
    groups = []
    for it in items:
        if it[5] and groups and groups[-1][-1][5] and groups[-1][-1][1] + 1 == it[0]:
            groups[-1].append(it)
        else:
            groups.append([it])
    notes, edits = [], []   # Reference 61.6
    for n, g in enumerate(groups, 1):
        ref = 'Reference %d.%d' % (chapter, n)
        text = '\n'.join(comment_body_cpp(src[it[2]:it[3]], it[4]) for it in g)
        text = re.sub(r'\s*\\$', '', text)   # Reference 61.7
        if g[0][5]:   # Reference 61.8
            k = g[-1][1] + 1
            while k < len(lines) and lines[k].strip() == '':
                k += 1
            anchor = lines[k].strip() if k < len(lines) else ''
            first = g[0]
            indent = src[starts[first[0]]:first[2]]
            cont = ' \\' if lines[g[-1][1]].rstrip().endswith('\\') else ''
            edits.append((starts[first[0]], starts[g[-1][1]] + len(lines[g[-1][1]]), indent + '// ' + ref + cont))
        else:
            it = g[0]
            line = lines[it[0]]
            code = (src[starts[it[0]]:it[2]] + ('' if it[4] == 'line' else src[it[3]:starts[it[1]] + len(lines[it[1]])])).strip()
            anchor = code
            if it[4] == 'line':
                cont = ' \\' if src[it[2]:it[3]].rstrip().endswith('\\') else ''
                edits.append((it[2], it[3], '// ' + ref + cont))
            else:
                edits.append((it[2], it[3], '/* ' + ref + ' */'))
        notes.append((n, anchor, text))
    out = src
    for s, e, r in sorted(edits, reverse=True):
        out = out[:s] + r + out[e:]
    return out, notes


# Reference 61.9
def process_py(src, chapter):
    toks = [t for t in tokenize.generate_tokens(io.StringIO(src).readline) if t.type == tokenize.COMMENT]
    lines = src.split('\n')
    items = []
    for t in toks:
        r, c = t.start
        if r == 1 and t.string.startswith('#!'):
            continue
        full = lines[r - 1][:c].strip() == ''
        items.append((r - 1, c, t.string, full))
    groups = []
    for it in items:
        if it[3] and groups and groups[-1][-1][3] and groups[-1][-1][0] + 1 == it[0]:
            groups[-1].append(it)
        else:
            groups.append([it])
    notes = []
    new = list(lines)
    drop = set()
    for n, g in enumerate(groups, 1):
        ref = 'Reference %d.%d' % (chapter, n)
        text = '\n'.join(re.sub(r'^# ?', '', it[2]) for it in g)
        r0 = g[0][0]
        if g[0][3]:
            k = g[-1][0] + 1
            while k < len(lines) and lines[k].strip() == '':
                k += 1
            anchor = lines[k].strip() if k < len(lines) else ''
            new[r0] = lines[r0][:g[0][1]] + '# ' + ref
            for it in g[1:]:
                drop.add(it[0])
        else:
            anchor = lines[r0][:g[0][1]].strip()
            new[r0] = lines[r0][:g[0][1]] + '# ' + ref
        notes.append((n, anchor, text))
    return '\n'.join(l for k, l in enumerate(new) if k not in drop), notes


# Reference 61.10
def process_ini(src, chapter):
    lines = src.split('\n')
    groups, cur = [], None
    for k, l in enumerate(lines):
        if l.lstrip().startswith('#'):
            if cur and cur[-1] + 1 == k: cur.append(k)
            else: cur = [k]; groups.append(cur)
        else:
            cur = None
    notes, new, drop = [], list(lines), set()
    for n, g in enumerate(groups, 1):
        ref = 'Reference %d.%d' % (chapter, n)
        text = '\n'.join(re.sub(r'^\s*# ?', '', lines[k]) for k in g)
        k = g[-1] + 1
        while k < len(lines) and lines[k].strip() == '':
            k += 1
        anchor = lines[k].strip() if k < len(lines) else ''
        new[g[0]] = '# ' + ref
        drop.update(g[1:])
        notes.append((n, anchor, text))
    return '\n'.join(l for k, l in enumerate(new) if k not in drop), notes


# Reference 61.11
HEADER = '''# xc3fsr source notes

Every comment of xc3fsr's own code (source/program, source/debug, tools, dev) lives here. The
code keeps `Reference <chapter>.<note>` where the comment was: the chapter is the file, the note its number in that file.
Each note starts with the code line it belongs to (the line after a whole-line comment, the line itself for a trailing one).
`dev/notes.py check` verifies that code and document match; `dev/notes.py next <file>` gives the next free reference.
The dev/ folder (this document and notes.py) is not part of the published source.
exlaunch (source/lib, source/rtld, ...), AMD's FidelityFX code (source/ffx) and the shaders keep their own comments.

'''


def code_only(line, py):
    if py:
        return re.sub(r'\s+#.*$', '', line).strip()
    try:
        for st, en, _ in reversed(cpp_comments(line)):
            line = line[:st] + line[en:]
    except ValueError:
        pass
    return line.strip()


def md_note(chapter, n, anchor, text, py=False):
    anchor = code_only(anchor, py)
    a = anchor.replace('`', "'")
    if len(a) > 110:
        a = a[:107] + '...'
    head = '#### %d.%d\n' % (chapter, n) + ('`%s`\n' % a if a else '')
    return head + '\n```text\n%s\n```\n\n' % text.rstrip()


def chapters_in_doc():
    if not os.path.exists(DOC):
        return {}
    return {m.group(2): int(m.group(1)) for m in re.finditer(r'^## (\d+)\. (\S+)$', open(DOC).read(), re.M)}


def ref(path, n):
    return '%d.%d' % (chapters_in_doc()[path], n)


def extract():
    if os.path.exists(DOC):
        sys.exit('docs/SOURCE_NOTES.md exists: extract runs once')
    doc = [HEADER]
    for c, f in enumerate(files(), 1):
        p = os.path.join(ROOT, f)
        src = open(p).read()
        proc = process_py if f.endswith('.py') else process_ini if f.endswith('.ini') else process_cpp
        new, notes = proc(src, c)
        open(p, 'w').write(new)
        doc.append('## %d. %s\n\n' % (c, f))
        if not notes:
            doc.append('(no notes)\n\n')
        for n, anchor, text in notes:
            doc.append(md_note(c, n, anchor, text, f.endswith((".py", ".ini"))))
        print('%2d %-45s %4d notes' % (c, f, len(notes)))
    os.makedirs(os.path.dirname(DOC), exist_ok=True)
    open(DOC, 'w').write(''.join(doc).rstrip() + '\n')


def check():
    doc = open(DOC).read()
    chapters = chapters_in_doc()
    in_doc = set(re.findall(r'^#### (\d+\.\d+)$', doc, re.M))
    seen, bad = {}, 0
    for f in files():
        if f not in chapters:
            print('%s: no chapter in the document' % f); bad += 1; continue
        src = open(os.path.join(ROOT, f)).read()
        py_comments = None
        if f.endswith('.py'):   # Reference 61.13
            py_comments = {t.start[0]: t.string for t in tokenize.generate_tokens(io.StringIO(src).readline) if t.type == tokenize.COMMENT}
        for k, line in enumerate(src.split('\n'), 1):
            for m in REF_RE.finditer(line if py_comments is None else py_comments.get(k, '')):
                r = '%s.%s' % m.groups()
                if int(m.group(1)) != chapters[f]:
                    print('%s:%d: %s is not this file\'s chapter (%d)' % (f, k, r, chapters[f])); bad += 1
                if r not in in_doc:
                    print('%s:%d: %s not in the document' % (f, k, r)); bad += 1
                if r in seen:
                    print('%s:%d: %s also at %s' % (f, k, r, seen[r])); bad += 1
                seen[r] = '%s:%d' % (f, k)
            if re.search(r'(^|\s)(//|/\*)', line) and not REF_RE.search(line) and f.endswith(('.cpp', '.hpp', '.inc')):
                # Reference 61.12
                if '"' not in line:
                    print('%s:%d: comment without a Reference' % (f, k)); bad += 1
    for r in sorted(in_doc - set(seen), key=lambda s: tuple(map(int, s.split('.')))):
        print('note %s: not referenced in the code' % r); bad += 1
    print('%d references, %d notes, %d problems' % (len(seen), len(in_doc), bad))
    return bad == 0


def next_ref(path):
    c = chapters_in_doc()[path]
    used = [int(n) for n in re.findall(r'^#### %d\.(\d+)$' % c, open(DOC).read(), re.M)]
    return '%d.%d' % (c, max(used, default=0) + 1)


if __name__ == '__main__':
    cmd = sys.argv[1] if len(sys.argv) > 1 else 'check'
    if cmd == 'extract': extract()
    elif cmd == 'check': sys.exit(0 if check() else 1)
    elif cmd == 'next': print(next_ref(sys.argv[2]))
    elif cmd == 'ref': print(ref(sys.argv[2], int(sys.argv[3])))
    else: sys.exit(__doc__)

#!/usr/bin/env python3
# Reference 69.1
import os, re, shutil, sys

ROOT = os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..'))
TOP = ['LICENSE', 'Makefile', 'README.md', 'CONFIG.md', 'config.ini', 'config.json', 'config.mk', 'exlaunch.sh', 'THIRD_PARTY_NOTICES.txt']
TREES = ['misc', 'source', 'tools']
SKIP_DIRS = {'source/debug', 'dev', '__pycache__'}


def skip_literal(s, i):
    # Reference 69.2
    c = s[i]
    if c == 'R' and s.startswith('R"', i) and (i == 0 or not (s[i - 1].isalnum() or s[i - 1] == '_')):
        k = s.index('(', i)
        delim = s[i + 2:k]
        return s.index(')' + delim + '"', k) + len(delim) + 2
    if c == '"':
        i += 1
        while s[i] != '"':
            i += 2 if s[i] == '\\' else 1
        return i + 1
    if c == "'":
        k = i - 1
        while k >= 0 and (s[k].isalnum() or s[k] in "'._"):
            k -= 1
        if k + 1 < i and s[k + 1].isdigit():
            return i + 1
        i += 1
        while s[i] != "'":
            i += 2 if s[i] == '\\' else 1
        return i + 1
    if s.startswith('//', i):
        j = s.find('\n', i)
        return len(s) if j < 0 else j
    if s.startswith('/*', i):
        return s.index('*/', i) + 2
    return None


def match_paren(s, i):
    # Reference 69.3
    depth = 0
    while True:
        j = skip_literal(s, i)
        if j is not None:
            i = j
            continue
        if s[i] == '(':
            depth += 1
        elif s[i] == ')':
            depth -= 1
            if depth == 0:
                return i
        i += 1


def find_calls(s, name):
    # Reference 69.4
    out, i = [], 0
    while i < len(s):
        j = skip_literal(s, i)
        if j is not None:
            i = j
            continue
        if s.startswith(name + '(', i) and (i == 0 or not (s[i - 1].isalnum() or s[i - 1] == '_')):
            e = match_paren(s, i + len(name))
            out.append((i, e + 1))
            i = e + 1
            continue
        i += 1
    return out


def strip_ifdefs(text):
    # Reference 69.5
    out, stack = [], []
    for line in text.split('\n'):
        t = line.strip()
        m = re.match(r'#\s*(ifdef|ifndef|if|else|elif|endif)\b\s*(.*)', t)
        keep = all(k for _, k in stack)
        if m:
            d, arg = m.group(1), m.group(2).split('//')[0].strip()
            if d in ('ifdef', 'ifndef') and arg == 'XC3FSR_DEBUG':
                stack.append(('ours', d == 'ifndef')); continue
            if d == 'if':
                stack.append(('other', True))
            elif d in ('else', 'elif') and stack and stack[-1][0] == 'ours':
                stack[-1] = ('ours', not stack[-1][1]); continue
            elif d == 'endif':
                kind, _ = stack.pop()
                if kind == 'ours': continue
            elif d in ('ifdef', 'ifndef'):
                stack.append(('other', True))
        if keep:
            out.append(line)
    assert not stack
    return '\n'.join(out)


def remove_calls(s, name):
    # Reference 69.6
    for a, e in reversed(find_calls(s, name)):
        end = e
        if name == 'XLOG':
            k = end
            while k < len(s) and s[k] in ' \t': k += 1
            if k < len(s) and s[k] == ';': end = k + 1
        b = a - 1
        while True:
            while b >= 0 and s[b] in ' \t\n': b -= 1
            ls = s.rfind('\n', 0, b + 1) + 1
            c = s.find('//', ls, b + 1)
            if c < 0 or '"' in s[ls:c]: break
            b = c - 1   # a trailing comment (Reference) after the if: look before it
        body = name == 'XLOG' and b >= 0 and (s[b] == ')' or s[:b + 1].endswith('else'))
        s = s[:a] + ('{}' if body else '\x00') + s[end:]
    return s


def drop_empty_ifs(s):
    # Reference 69.7
    out, i = [], 0
    pat = re.compile(r'(?m)^([ \t]*)if \(')
    while True:
        m = pat.search(s, i)
        if not m:
            out.append(s[i:]); break
        open_ = m.end() - 1
        close = match_paren(s, open_)
        cond = s[open_ + 1:close]
        rest = s[close + 1:]
        m2 = re.match(r'[ \t]*\{\}[ \t]*(//[^\n]*)?\n', rest)
        pure = not re.search(r'\(|\+\+|--|[^=!<>]=[^=]', cond)
        if m2 and pure and not re.match(r'\s*else\b', rest[m2.end():]):
            out.append(s[i:m.start()])
            i = close + 1 + m2.end()
        else:
            out.append(s[i:close + 1])
            i = close + 1
    return ''.join(out)


def tidy(s):
    # Reference 69.8
    lines = s.split('\n')
    out = []
    for k, line in enumerate(lines):
        removed = '\x00' in line and re.sub(r'//\s*Reference [0-9.]+', '', line.replace('\x00', '')).strip() in ('', ';')
        if removed:
            while out and re.fullmatch(r'\s*//\s*Reference [0-9.]+', out[-1]):
                out.pop()
            continue
        line = re.sub(r'\x00\s*(//\s*Reference [0-9.]+)?', '', line)
        out.append(line.rstrip())
    s = '\n'.join(out)
    s = re.sub(r'\{ +\}', '{}', s)
    s = re.sub(r'\n{3,}', '\n\n', s)
    return s


def fold_debug_build(s):
    s = s.replace('!XC3FSR_DEBUG_BUILD && ', '')
    s = re.sub(r'XC3FSR_DEBUG_BUILD \? [^:;]+ : 0', '0', s)
    s = re.sub(r'if \(!XC3FSR_DEBUG_BUILD \|\| [^)]*\)\) ', '', s)
    assert 'XC3FSR_DEBUG_BUILD' not in s, 'XC3FSR_DEBUG_BUILD left'
    return s


def process_cpp(path, s):
    s = strip_ifdefs(s)
    s = remove_calls(s, 'XDBG')
    s = remove_calls(s, 'XLOG')
    s = drop_empty_ifs(s)
    if path.endswith('debug.hpp'):
        return None
    s = fold_debug_build(s)
    s = re.sub(r'(?m)^.*XC3FSR_DEBUG_(VALUE|ARRAY).*$', '\x00', s)   # Reference 69.10
    s = re.sub(r'(?m)^#define XC3FSR_TUNABLE.*$', '\x00', s)
    s = re.sub(r'XC3FSR_TUNABLE\((\w+), (\w+), ([^)]+)\)( ?)', lambda m: 'static constexpr %s %s = %s;%s' % (m.group(1), m.group(2), m.group(3), ' ' if m.group(4) else ''), s)
    s = re.sub(r'#include "(debug|census|gputrace|frameprobe|shaderdump|shader_names)\.hpp"\n', '', s)
    if path.endswith('nvn_procs.hpp'):   # Reference 69.11
        s = s.replace('#define XC3FSR_NVN_PROCS_RELEASE(X)', '#define XC3FSR_NVN_PROCS(X)')
        s = re.sub(r'(?m)^#define XC3FSR_NVN_(DEBUG_PROCS|PROCS)\(X\) (?:XC3FSR_NVN_PROCS_RELEASE|$).*$', '\x00', s)
        s = re.sub(r'(?m)^#define XC3FSR_NVN_DEBUG_PROCS\(X\)\s*$', '\x00', s)
    if path.endswith('log.hpp'):
        s = re.sub(r'.*Discard.*\n|.*#define XLOG.*\n|.*Reference 23\.5\n', '', s)
        s = re.sub(r'(?m)^#define \x00? ?\(\(void\)0\)[ \t]*\n?', '', s)   # Reference 69.12
    s = tidy(s)
    body = re.sub(r'#pragma once|#include.*|//.*|\s', '', s)
    if not body or path.endswith('shader_names.hpp'):
        return None   # Reference 69.9
    for m in re.finditer(r'\b(if|for)\s*\((?:[^{};]|\n)*?\)\s*\{\}|\belse\s*\{\}', s):
        print('  leftover empty statement in %s: %s' % (path, ' '.join(m.group(0).split())[:110]))
    return s


def copy_tree(dst):
    if os.path.exists(dst): shutil.rmtree(dst)
    os.makedirs(dst)
    for f in TOP:
        shutil.copy(os.path.join(ROOT, f), os.path.join(dst, f))
    for t in TREES:
        for root, dirs, files in os.walk(os.path.join(ROOT, t)):
            rel = os.path.relpath(root, ROOT)
            dirs[:] = [d for d in dirs if os.path.join(rel, d) not in SKIP_DIRS and d not in SKIP_DIRS]
            os.makedirs(os.path.join(dst, rel), exist_ok=True)
            for f in files:
                src = os.path.join(root, f)
                out = os.path.join(dst, rel, f)
                if rel == 'source/program' and f.endswith(('.cpp', '.hpp')):
                    s = process_cpp(f, open(src).read())
                    if s is not None:
                        open(out, 'w').write(s)
                else:
                    shutil.copy(src, out)


def build_files(dst):
    mk = open(os.path.join(dst, 'Makefile')).read()
    # Reference 69.13
    mk = re.sub(r'# `make DEBUG=1`: its own elf[^\n]*\nifeq \(\$\(DEBUG\),1\)\n[^\n]*\n[^\n]*\nendif\n\n?', '', mk)
    mk = re.sub(r'# `make DEBUG=1`: logging[^\n]*\nifeq \(\$\(DEBUG\),1\)\n[^\n]*XC3FSR_DEBUG\nelse\n((?:(?!endif\n)[^\n]*\n)*)endif\n', lambda m: m.group(1), mk)
    assert 'DEBUG' not in mk and 'RELEASE_ASFLAGS := -g0' in mk, 'Makefile release block'
    open(os.path.join(dst, 'Makefile'), 'w').write(mk)
    cm = os.path.join(dst, 'misc/mk/common.mk')
    c = open(cm).read()
    c = c.replace('$(notdir $(CURDIR))$(if $(filter 1,$(DEBUG)),_debug)', '$(notdir $(CURDIR))')
    c = re.sub(r'# xc3fsr: `make DEBUG=1`[^\n]*\n#[^\n]*\nifeq \(\$\(DEBUG\),1\)\nBUILD\t\t:=\tbuild_debug\nelse\nBUILD\t\t:=\tbuild\nendif\n', 'BUILD\t\t:=\tbuild\n', c)
    c = re.sub(r'ifneq \(\$\(DEBUG\),1\)\nMODULES\t\t:=\t\$\(filter-out \$\(ROOT_SOURCE\)/debug,\$\(MODULES\)\)\nendif\n', '', c)
    assert 'DEBUG' not in c, 'common.mk DEBUG left'
    open(cm, 'w').write(c)
    rd = os.path.join(dst, 'README.md')
    r = open(rd).read()
    i = r.find('## Release and debug builds')
    if i >= 0:
        j = r.find('\n## ', i + 3)
        r = r[:i] + (r[j + 1:] if j >= 0 else '')
    open(rd, 'w').write(r.rstrip('\n') + '\n')


if __name__ == '__main__':
    dst = sys.argv[1]
    copy_tree(dst)
    build_files(dst)
    print('public source ->', dst)

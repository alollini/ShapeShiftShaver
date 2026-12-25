#!/usr/bin/env python3
"""check.py [BASE] - what changed for one system only, since commit BASE
(default: "Checked up to" in docs/ports.txt): each place is to be looked at
for the Raspberry Pi 5 and Haiku too. Listed: changed lines that stand inside
an #if naming a system or a processor, and every change in the files of one
system (MacOSX, Windows, x86 code), in configure.ac and in the workflows.
Then: put right what is missing, and write the new commit in docs/ports.txt."""
import re, subprocess, sys
NAMES = re.compile(r'__APPLE__|__MACH__|MACOSX|_?WIN32|_WIN64|__linux__|\blinux\b|__x86_64__|__i386__|'
                   r'__aarch64__|__arm64__|_M_X64|__HAIKU__|__FreeBSD__|SDL_PLATFORM')
OWN = re.compile(r'/MacOSX/|/Windows/|x86|dyngen_precompiled|configure\.ac$|Makefile\.in$|^\.github/')
SKIP = re.compile(r'^(docs|tools)/|/BeOS/|/AmigaOS/|\.(txt|md|png|wav|xib|plist|pbxproj)$')

def git(*a):
    return subprocess.run(('git',) + a, capture_output=True, encoding='utf-8', errors='replace', check=True).stdout

def conditions(text):
    """for each line, the platform conditions it stands in"""
    stack, out = [], []
    for line in text.split('\n'):
        m = re.match(r'\s*#\s*(ifdef|ifndef|if|elif|else|endif)\b(.*)', line)
        if m and m[1] in ('if', 'ifdef', 'ifndef'):
            stack.append(m[2].strip())
        elif m and m[1] == 'elif' and stack:
            stack[-1] = m[2].strip() + ' | not ' + stack[-1]
        elif m and m[1] == 'else' and stack:
            stack[-1] = 'not ' + stack[-1]
        out.append(' & '.join(c for c in stack if NAMES.search(c)))
        if m and m[1] == 'endif' and stack:
            stack.pop()
    return out

top = git('rev-parse', '--show-toplevel').strip()
base = sys.argv[1] if len(sys.argv) > 1 else \
    re.search(r'Checked up to:? +([0-9a-f]{7,40})', open(top + '/docs/ports.txt').read())[1]
n = 0
for f in git('-C', top, 'diff', '--name-only', '--diff-filter=d', base, 'HEAD').split('\n'):
    if not f or SKIP.search(f):
        continue
    lines = git('-C', top, 'show', 'HEAD:' + f).split('\n')
    cond, own, shown = conditions('\n'.join(lines)), OWN.search(f), False
    for h in re.finditer(r'^@@ -\S+ \+(\d+)(?:,(\d+))? @@', git('-C', top, 'diff', '-U0', base, 'HEAD', '--', f), re.M):
        a, c = int(h[1]), int(h[2] or 1)
        c = max(c, 1)						# only lines taken out: the place where they were
        hit = [i for i in range(a, min(a + c, len(lines) + 1)) if own or cond[i - 1] or NAMES.search(lines[i - 1])]
        if hit:
            if not shown:
                print('\n' + f); shown = True
            i = hit[0]; n += 1
            print('  %5d %-4s %s   %s' % (i, '+%d' % (len(hit) - 1) if len(hit) > 1 else '',
                                       lines[i - 1].strip()[:90], '[' + cond[i - 1][:60] + ']' if cond[i - 1] else ''))
print('\n%d places since %s' % (n, base[:8]))

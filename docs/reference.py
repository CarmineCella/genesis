#!/usr/bin/env python3
"""reference.py -- writes the Reference section of the Genesis manual from the sources.

    python3 docs/reference.py src/core.h src/stdlib.gen ... > docs/reference.tex

The files are listed in the order given. A file with no entries, such as a header that only
includes others, is left out.

In a Genesis file (.gen) it reads every def name (params) ... that starts a line; the text
of the entry is the comment that starts with three hash signs on that line.

In a C++ header it reads two kinds of table entry:

    {"if", "test then else?"}                 a special form, inside a `Form name[] = { ... };` table
    Prim{"range", "start? end step?", f}      a primitive, anywhere; also through a macro whose
    P("sum", "x", ...)  U("sqrt", f)          #define starts with Prim{name, ...

The text of an entry is the comment that starts with three slashes on the line where the entry
begins. One comment serves all the entries of its line: either one text for each, separated
by " | ", or a single text for all of them. A comment on a line with no entry continues the
text of the line before. [Title] at the start of a comment opens a group of entries. Words
between `backquotes` are set as code. An entry with no text is listed, and reported on stderr.
A comment of this kind before the first entry of a file is the introduction of its section.
"""
import re
import sys
from pathlib import Path

STRING = r'"((?:[^"\\]|\\.)*)"'
FORM = re.compile(r'\{\s*' + STRING + r'\s*,\s*' + STRING + r'\s*\}')
FORM_TABLE = re.compile(r'\bForm\s+\w+\s*\[\s*\]\s*=')
DEFUN = re.compile(r'^def\s+(\S+)\s+\(([^()]*)\)')
MACRO = re.compile(r'#define\s+(\w+)\(\s*name\b[^)]*\)\s+Prim\{\s*name\s*,\s*(?:' + STRING + r'|(\w+))')


def tex(s):
    """Plain text made safe for LaTeX."""
    special = {'\\': r'\textbackslash{}', '{': r'\{', '}': r'\}', '$': r'\$', '&': r'\&', '#': r'\#',
               '_': r'\_', '%': r'\%', '^': r'\^{}', '~': r'\~{}', '<': r'\textless{}', '>': r'\textgreater{}'}
    return ''.join(special.get(c, c) for c in s)


def code(s):
    """Text for \\texttt: as tex(), with < and > left alone and no ligature for -- or '."""
    special = {'\\': r'\textbackslash{}', '{': r'\{', '}': r'\}', '$': r'\$', '&': r'\&', '#': r'\#',
               '_': r'\_', '%': r'\%', '^': r'\^{}', '~': r'\~{}', '-': r'-{}', "'": r'\textquotesingle{}'}
    return ''.join(special.get(c, c) for c in s)


def prose(s):
    """A description: `backquoted` parts as code, the rest as text."""
    parts = s.split('`')
    return ''.join(r'\code{' + code(p) + '}' if i % 2 else tex(p) for i, p in enumerate(parts))


def group_of(doc):
    """A comment split into its [Title], or None, and the rest."""
    m = re.match(r'\[([^\]]*)\]\s*', doc)
    return (m.group(1), doc[m.end():]) if m else (None, doc)


def defuns(path):
    """The functions of one Genesis file, in order: dicts with kind, name, sig, text, group.
    A comment before the first of them is given as an entry of kind intro."""
    out = []
    for line in path.read_text().splitlines():
        source, _, doc = line.partition('###')
        group, doc = group_of(doc.strip())
        if m := DEFUN.match(source):
            out.append(dict(kind='function', name=m.group(1), sig=' '.join(m.group(2).split()), text=doc, group=group))
        elif doc and out:                         # a comment alone: more text for the function above
            out[-1]['text'] = (out[-1]['text'] + ' ' + doc).strip()
        elif doc:
            out.append(dict(kind='intro', name='', sig='', text=doc, group=None))
    return out


def entries(path):
    """The documented entries of one header, in order: dicts with kind, name, sig, text, group."""
    lines = path.read_text().splitlines()
    macros = {}                                   # macro name -> its fixed signature, or None if it is an argument
    for line in lines:
        if m := MACRO.search(line):
            macros[m.group(1)] = m.group(2)
    heads = '|'.join([r'Prim\{'] + [r'\b' + re.escape(k) + r'\(' for k in macros])
    prim = re.compile('(' + heads + r')\s*' + STRING + r'(?:\s*,\s*' + STRING + ')?')

    out, in_forms, last = [], False, []           # last: the entries of the most recent line that had any
    for line in lines:
        if line.lstrip().startswith('#define'):
            continue
        source, _, doc = line.partition('///')
        doc = doc.strip()
        if FORM_TABLE.search(source):
            in_forms = True
        found = []
        if in_forms:
            found = [dict(kind='form', name=m.group(1), sig=m.group(2)) for m in FORM.finditer(source)]
        else:
            for m in prim.finditer(source):
                head = m.group(1).rstrip('({')
                sig = macros[head] if macros.get(head) is not None else m.group(3)
                if sig is None:
                    sys.exit(f'{path}: no signature for {m.group(2)}')
                found.append(dict(kind='function', name=m.group(2), sig=sig))
        if in_forms and '};' in source:
            in_forms = False

        group, doc = group_of(doc)
        if found:
            texts = [t.strip() for t in doc.split(' | ')]
            if len(texts) != len(found):
                if len(texts) > 1:
                    sys.exit(f'{path}: {len(texts)} texts for {len(found)} entries on the line of {found[0]["name"]}')
                texts = texts * len(found)
            for e, t in zip(found, texts):
                e.update(text=t, group=None)
            found[0]['group'] = group
            out += found
            last = found
        elif doc and last:                        # a comment alone: more text for the entries above
            for e in last:
                e['text'] = (e['text'] + ' ' + doc).strip()
        elif doc:
            last = [dict(kind='intro', name='', sig='', text=doc, group=None)]
            out += last
    return out


def main(paths):
    print('% Written by docs/reference.py from the sources in src. Do not edit: run "make docs".')
    missing = 0
    for path in (Path(p) for p in paths):
        found = entries(path) if path.suffix == '.h' else defuns(path)
        if not any(e['kind'] != 'intro' for e in found):
            continue
        print(f'\n\\subsection{{Defined in \\code{{{code(path.name)}}}}}')
        for e in found:
            if e['kind'] == 'intro':
                print('\n' + prose(e['text']))
        for kind, title in (('form', 'Special forms'), ('function', 'Functions')):
            rows = [e for e in found if e['kind'] == kind]
            if not rows:
                continue
            print(f'\n\\subsubsection*{{{title}}}')
            print('\\begin{reference}')
            for e in rows:
                if e['group']:
                    print(f'\\group{{{tex(e["group"])}}}')
                call = '(' + e['name'] + (' ' + e['sig'] if e['sig'] else '') + ')'
                if not e['text']:
                    missing += 1
                    print(f'{path}: no text for {call}', file=sys.stderr)
                print(f'\\entry{{{code(call)}}}{{{prose(e["text"])}}}')
            print('\\end{reference}')
    if missing:
        print(f'{missing} entries without text', file=sys.stderr)


if __name__ == '__main__':
    if len(sys.argv) < 2:
        sys.exit(__doc__)
    main(sys.argv[1:])

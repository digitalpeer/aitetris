#!/usr/bin/env python3
"""One-shot whitespace reformat for aitetris agent-written C++.

Matches the original author's habit (legacy/src/{main.cpp,tetris/*.cpp}):
a blank line after every closer-only line.

Rule (census of legacy/ originals: 24/27/16/20 blank-after vs 2/6/4/3
statement-after per file; runs and else-continuations packed):
  - A line that is only a closing brace (any indent, optional ';' and
    optional trailing // comment) gets exactly one blank line after it,
    EXCEPT when the next line is:
      * blank (already compliant)
      * another closer-only line (nested runs stay packed)
      * an else / case / default continuation (packed)
      * end of file
  Insertion only; never removes or reindents anything. Idempotent.
"""
import re
import sys

CLOSER = re.compile(r'^[ \t]*\}[ \t]*;?[ \t]*(//[^\n]*)?$')
CONT = re.compile(r'^[ \t]*(else\b|case\b|default\b|#endif\b|#else\b)')


def transform(text):
    lines = text.split('\n')
    out = []
    n = len(lines)
    for i, line in enumerate(lines):
        out.append(line)
        if not CLOSER.match(line):
            continue
        if i + 1 >= n:
            continue  # EOF
        nxt = lines[i + 1]
        if nxt.strip() == '':
            continue  # already blank
        if CLOSER.match(nxt):
            continue  # packed run
        if CONT.match(nxt):
            continue  # else/case continuation
        out.append('')
    return '\n'.join(out)


def main(paths):
    for path in paths:
        with open(path, encoding='utf-8') as f:
            text = f.read()
        new = transform(text)
        if new != text:
            with open(path, 'w', encoding='utf-8') as f:
                f.write(new)
            print('updated %s' % path)
        else:
            print('unchanged %s' % path)


if __name__ == '__main__':
    main(sys.argv[1:])
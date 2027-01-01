#!/usr/bin/env python3
"""Every text of the interface has its translations, each with the same places for numbers, and none is left over."""
import glob, os, re, sys
os.chdir(os.path.dirname(os.path.abspath(__file__)) + '/..')
S = r'"((?:[^"\\]|\\.)*)"'
table = re.findall(r'^    \{%s, \{%s, %s\}\},$' % (S, S, S), open('src/core/words.c').read(), re.M)
wrong = []; keys = [t[0] for t in table]
if len(keys) != len(set(keys)): wrong.append('twice: %s' % {k for k in keys if keys.count(k) > 1})
code = {f: open(f).read() for f in glob.glob('src/*/*.c') if not f.endswith('words.c')}; all_code = '\n'.join(code.values())
for t in table:
    if len({tuple(re.findall(r'%[-.\d]*[a-z%]', x)) for x in t}) != 1: wrong.append('numbers differ: %s' % (t,))
    if not all(t): wrong.append('empty: %s' % (t,))
    if '"%s"' % t[0] not in all_code: wrong.append('not used: ' + t[0])
used = set(re.findall(r'\b_\(%s\)' % S, all_code)) | set(re.findall(r'\b(?:fail|show|progress)\(%s' % S, all_code))
for block in re.findall(r'(?:static )?const char \*const (?:OPTIONS|NAMES|ABOUT|TEXT|WAYS|MORE|WHAT|BAR|HINTS)\[\] = \{(.*?)\};', all_code, re.S): used |= set(re.findall(S, block))
used |= {m for m in re.findall(r'result->message, "?%s' % S, all_code)} | set(re.findall(r'sizeof result->message, %s' % S, all_code)) - {'%s'}
for k in sorted(used - set(keys) - {'', '%s'}): wrong.append('no translation: ' + k)
print('%d texts in 3 languages, %d wrong' % (len(table), len(wrong))); print('\n'.join(wrong)); sys.exit(bool(wrong))

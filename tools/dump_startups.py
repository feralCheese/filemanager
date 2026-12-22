import re

data = open(r'C:\RetroDev\projects\amiga\winuae\filemanager.adf', 'rb').read()

# Find script-like plaintext (lines of AmigaDOS commands)
i = 0
for m in re.finditer(rb'[\x09\x0a\x0d\x20-\x7e]{20,}', data):
    s = m.group()
    txt = s.decode('ascii')
    # show blocks that look like command scripts
    if any(k in txt for k in ('Execute', 'execute', 'RUN', 'run', 'CD', 'Assign', 'assign', 'Path', 'C:', 'S:', 'Shell', 'startup')):
        print(m.start(), repr(txt[:400]))
        print('---')
import os, struct

base = r'C:\RetroDev\projects\amiga\winuae'
wb = open(os.path.join(base, 'Workbench v1.3 rev 34.20 (1988)(Commodore)(A500-A2000)(GB)(Disk 1 of 2)(Workbench).adf'), 'rb').read()

def render(d):
    return ''.join(chr(c) if 32 <= c < 127 else '.' for c in d)

patterns = [b'expansion.library', b'dos.library', b's:Startup-Sequence', b'Startup-Sequence', b'DEvices:', b'Libraries:']
for pat in patterns:
    start = 0
    seen = 0
    while seen < 3:
        i = wb.find(pat, start)
        if i < 0:
            break
        print(pat, '->', i, '(0x%x)' % i)
        s = wb[max(0, i - 40):i + len(pat) + 80]
        print('   hex:', s.hex(' '))
        print('   txt:', render(s))
        start = i + 1
        seen += 1
    if seen == 0:
        print(pat, '-> NOT FOUND')
    print()
import re, sys

path = sys.argv[1] if len(sys.argv) > 1 else r'C:\RetroDev\projects\amiga\winuae\filemanager.adf'
data = open(path, 'rb').read()

for m in re.finditer(rb'[\x20-\x7e]{6,}', data):
    print(m.start(), m.group().decode('ascii'))
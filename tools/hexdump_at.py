import sys

path, off, n = sys.argv[1], int(sys.argv[2]), int(sys.argv[3]) if len(sys.argv) > 3 else 256
data = open(path, 'rb').read()
for row in range(0, n, 16):
    chunk = data[off + row: off + row + 16]
    if not chunk:
        break
    hexs = ' '.join('%02x' % b for b in chunk)
    txt = ''.join(chr(c) if 32 <= c < 127 else '.' for c in chunk)
    print('%06x  %-47s  %s' % (off + row, hexs, txt))
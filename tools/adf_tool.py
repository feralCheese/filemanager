#!/usr/bin/env python3
"""Minimal ADF (AMPICOMPRESSED=no, MFM, 880K) reader/writer.

Usage:
  adf_tool.py read  <file.adf>              - list blocks (name, type, size, block#)
  adf_tool.py cat   <file.adf> <name>       - dump a file's contents
  adf_tool.py append <file.adf> <name> <textfile>  - append text to an existing text file block
"""
import sys

SECTOR = 512
HDR_SECTORS = 2

def read_blocks(data):
    n = len(data) // SECTOR
    hdrs = []
    # block headers are in the first 2 sectors
    pos = 0
    for i in range(16):
        sec = data[pos:pos+SECTOR]
        for j in range(4):
            rec = sec[j*128:(j+1)*128]
            if len(rec) < 4:
                continue
            words = int.from_bytes(rec[0:4], 'big') & 0x7FFF
            if words < HDR_SECTORS:
                continue
            hdr_bytes = data[words*SECTOR:(words+1)*SECTOR]
            if len(hdr_bytes) < 10:
                continue
            num = hdr_bytes[7] | (hdr_bytes[8] << 8) | (hdr_bytes[9] << 16)
            if num >= len(data) // SECTOR:
                # garbage record whose first 4 bytes coincidentally look like a ptr
                continue
            if num == 0 and rec[4] not in (0, -1, -2, -3) and rec[4] > 4:
                continue
            if True:
                typ = rec[4]
                name = rec[5:36].split(b'\x00')[0].decode('ascii', 'replace')
                size = hdr_bytes[4] | (hdr_bytes[5] << 8) | (hdr_bytes[6] << 16)
                num = hdr_bytes[7] | (hdr_bytes[8] << 8) | (hdr_bytes[9] << 16)
                hdrs.append(dict(slot=i, rec=j, type=typ, name=name, size=size, num=num))
        pos += SECTOR
        if pos >= HDR_SECTORS * SECTOR:
            break
    return hdrs

def file_data(data, blk):
    out = b''
    n = blk['num']
    for k in range(blk['size']):
        out += data[(n + k) * SECTOR:(n + k + 1) * SECTOR]
    return out[:blk['size']]

def main():
    cmd = sys.argv[1]
    path = sys.argv[2]
    data = bytearray(open(path, 'rb').read())
    hdrs = read_blocks(data)

    if cmd == 'read':
        for h in hdrs:
            kind = {0:'DISK', -1:'HDR', -2:' undefined', -3:'ROOT'}.get(h['type'], f"type{h['type']}")
            extra = f" real#={h['num']}" if h['type'] == -3 else ''
            print(f"slot={h['slot']}.{h['rec']} name={h['name']!r:30} {kind:8} size={h['size']}{extra}")
    elif cmd == 'cat':
        name = sys.argv[3].lower()
        for h in hdrs:
            if h['name'].lower() == name and h['type'] == -3:
                sys.stdout.write(file_data(data, h).decode('ascii', 'replace'))
    elif cmd == 'append':
        name = sys.argv[3].lower()
        text = open(sys.argv[4], 'rb').read()
        for h in hdrs:
            if h['name'].lower() == name and h['type'] == -3:
                old = file_data(data, h)
                assert b'\x03' not in old, 'BLOCKREADEND inside file?'
                if not old.endswith(b'\n'):
                    text = b'\n' + text
                new = old + text
                # find free blocks after the file
                used = set()
                for o in hdrs:
                    if o['type'] >= 0:
                        # file blocks are physically contiguous starting at 'num'
                        for k in range(o['size']):
                            used.add((o['num'] + k) if o['type'] != -3 else -999)
                # simpler: scan all sectors for real files
                for o in hdrs:
                    if o['type'] >= 0:
                        used.update(range(o['num'], o['num'] + o['size']))
                # also headers sectors 0..1 are reserved; file block 0 of first file usually at 2
                free = []
                cand = 2
                total = len(data) // SECTOR
                while len(free) < len(new) // SECTOR + 1 and cand < total:
                    if cand not in used:
                        free.append(cand)
                    cand += 1
                assert len(free) * SECTOR >= len(new), f'not enough free space: have {len(free)} sectors need {len(new)//SECTOR+1}'
                # assign physically contiguous? ADF requires blocks logically sequential;
                # physical can be scattered BUT sequential is safest. Here blocks are
                # already contiguous on the WB disk; find a contiguous run.
                run = None
                start = 2
                while start < total:
                    if all((start + i) not in used for i in range(len(new) // SECTOR + 1)):
                        run = start
                        break
                    start += 1
                assert run is not None, 'no contiguous free run'
                for i in range(len(new) // SECTOR + 1):
                    data[(run + i) * SECTOR:(run + i + 1) * SECTOR] = (
                        new[i*SECTOR:(i+1)*SECTOR].ljust(SECTOR, b'\x00'))
                # update header
                hslot_rec = hdrs[[i for i,h in enumerate(hdrs) if h['name'].lower()==name and h['type']==-3][0]]
                hdr_pos = hslot_rec['slot']*SECTOR + hslot_rec['rec']*4
                total_size = len(new)
                rec = data[hdr_pos:hdr_pos+4]
                words = int.from_bytes(rec[0:4], 'big') & 0x7FFF
                hdr_bytes = data[words*SECTOR:(words+1)*SECTOR]
                hdr_bytes[4] = total_size & 0xFF
                hdr_bytes[5] = (total_size >> 8) & 0xFF
                hdr_bytes[6] = (total_size >> 16) & 0xFF
                data[words*SECTOR:(words+1)*SECTOR] = hdr_bytes
                data[hdr_pos:hdr_pos+128] = rec  # unchanged
                open(path, 'wb').write(bytes(data))
                print(f'appended {len(text)} bytes to {name}: {len(old)} -> {total_size}, blocks at {run}')
                return
        raise SystemExit(f'file {name!r} not found')

if __name__ == '__main__':
    main()
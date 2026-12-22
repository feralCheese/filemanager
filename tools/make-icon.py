# Writes FileManager.info: a classic Workbench TOOL icon (double-click runs
# the program) whose picture is a folder. 4 colours, 2 bitplanes:
#   pen 0 background, 1 outline (black on 3.x, white on 1.3),
#   2 paper (white on 3.x), 3 folder (blue on 3.x, orange on 1.3).
# Usage: python make-icon.py <out.info>
import struct, sys

W, H = 40, 20

def draw():
    """A folder: tab and back panel, a sheet of paper peeking out, the
    front flap over it. Returns rows of pens 0-3."""
    g = [[0] * W for _ in range(H)]
    def rect(x0, y0, x1, y1, fill, edge=1):
        for y in range(y0, y1 + 1):
            for x in range(x0, x1 + 1):
                g[y][x] = edge if y in (y0, y1) or x in (x0, x1) else fill
    rect(3, 1, 11, 4, 3)        # tab
    rect(2, 3, 37, 17, 3)       # back panel
    g[3][4:11] = [3] * 7        # tab opens into the panel
    rect(8, 5, 31, 13, 2)       # the sheet
    for y, x0, x1 in ((7, 10, 27), (9, 10, 22)): # "text" on it
        for x in range(x0, x1 + 1):
            g[y][x] = 1 if x % 3 else 2
    rect(1, 10, 38, 18, 3)      # front flap, a little wider
    return g

def main(out):
    rows = draw()
    w, h, depth = W, H, 2
    wpr = (w + 15) // 16
    planes = []
    for p in range(depth):
        data = bytearray()
        for r in rows:
            bits = 0
            for x in range(wpr * 16):
                pen = r[x] if x < w else 0
                bits = (bits << 1) | ((pen >> p) & 1)
            data += bits.to_bytes(wpr * 2, 'big')
        planes.append(bytes(data))
    gadget = struct.pack('>IhhhhHHHIIIIIHI',
                         0,            # NextGadget
                         0, 0, w, h,   # LeftEdge TopEdge Width Height
                         0x0004,       # Flags: GADGIMAGE, complement highlight
                         0x0003,       # Activation: RELVERIFY | GADGIMMEDIATE
                         0x0001,       # GadgetType: BOOLGADGET
                         1, 0, 0, 0, 0,  # Render (present), Select, Text, MutEx, Special
                         0,            # GadgetID
                         1)            # UserData: WB_DISKREVISION 1
    disk = struct.pack('>HH', 0xE310, 1) + gadget + struct.pack(
        '>BBIIiiIIi',
        3, 0,                 # do_Type WBTOOL, pad
        0, 0,                 # DefaultTool, ToolTypes: none
        -2147483648, -2147483648,  # NO_ICON_POSITION: Workbench places it
        0, 0,                 # DrawerData, ToolWindow
        8192)                 # StackSize (the program uses its own stack)
    assert len(disk) == 78, len(disk)
    image = struct.pack('>hhhhhIBBI', 0, 0, w, h, depth, 1, 3, 0, 0)
    with open(out, 'wb') as f:
        f.write(disk + image + b''.join(planes))
    print(f'{out}: {w}x{h}, {len(disk) + len(image) + sum(map(len, planes))} bytes')

if __name__ == '__main__':
    main(sys.argv[1] if len(sys.argv) > 1 else 'FileManager.info')

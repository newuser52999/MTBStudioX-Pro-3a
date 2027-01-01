"""Independent pixel reconstruction check using all five PNG scanline filters."""
import struct, sys, zlib
from pathlib import Path
sys.path[:0]=[str(Path(__file__).resolve().parent),str(Path(__file__).resolve().parents[1]/'ReCreate')]
from operations import paint_png

def chunk(key,payload):
    return struct.pack('>I',len(payload))+key+payload+struct.pack('>I',zlib.crc32(key+payload))

for channels in (3,4):
    w,h=7,5
    rows=[bytes((x*x+17*y+11*x*y)%256 for x in range(w*channels)) for y in range(h)]
    body=bytearray()
    for y,row in enumerate(rows):
        body.append(y)
        for x,sample in enumerate(row):
            l=row[x-channels] if x>=channels else 0
            u=rows[y-1][x] if y else 0
            d=rows[y-1][x-channels] if x>=channels and y else 0
            da,db,dc=abs(u-d),abs(l-d),abs(l+u-2*d)
            paeth=l if da<=db and da<=dc else u if db<=dc else d
            body.append((sample-[0,l,u,(l+u)//2,paeth][y])%256)
    compressed=zlib.compress(body)
    stream=b'\x89PNG\r\n\x1a\n'+chunk(b'IHDR',struct.pack('>IIBBBBB',w,h,8,2 if channels==3 else 6,0,0,0))+chunk(b'IDAT',compressed[:8])+chunk(b'IDAT',compressed[8:])+chunk(b'IEND',b'')
    color=[20,30,40,50][:channels]
    out=paint_png(stream,[1,1,3,2],color)
    decoded=zlib.decompress(out[41:41+struct.unpack_from('>I',out,33)[0]])
    expected=b''.join(b'\0'+(r[:channels]+bytes(color)*3+r[4*channels:] if i in (1,2) else r) for i,r in enumerate(rows))
    if decoded!=expected:raise RuntimeError('mask leaked')
    print('PASS',channels,'channels, 6 edited pixels and 29 unchanged, all 5 filters')

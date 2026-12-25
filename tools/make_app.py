#!/usr/bin/env python3
"""Build original SPX1 package from already assembled code and data sections."""
import argparse, pathlib, struct, zlib
p=argparse.ArgumentParser()
p.add_argument('code',type=pathlib.Path);p.add_argument('data',type=pathlib.Path)
p.add_argument('output',type=pathlib.Path);p.add_argument('--entry',type=int,default=0)
p.add_argument('--memory',type=int,default=256)
a=p.parse_args()
c=a.code.read_bytes();d=a.data.read_bytes()
if not (0<len(c)<=4096 and 0<=len(d)<=a.memory<=4096 and 0<=a.entry<len(c)):
    p.error('invalid segment bounds or entry')
payload=c+d
a.output.write_bytes(struct.pack('<4sHHIIIIII',b'SPX1',1,0x8664,32,len(c),len(d),a.memory,a.entry,zlib.crc32(payload))+payload)

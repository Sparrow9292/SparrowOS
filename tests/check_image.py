#!/usr/bin/env python3
"""Verify the disk's GPT CRCs, EFI filesystem and embedded native executable."""
import struct, zlib, pathlib, hashlib, sys, uuid
root=pathlib.Path(__file__).resolve().parents[1]
img=(root/'build/SparrowOS-0.3.1.img').read_bytes()
payload=(root/'build/BOOTX64.EFI').read_bytes()
def u(fmt,data,off):return struct.unpack_from('<'+fmt,data,off)
def sector(n):return img[n*512:(n+1)*512]
def crc(data):return zlib.crc32(data)&0xffffffff
assert len(img)%512==0 and sector(0)[510:512]==b'\x55\xaa'
total=len(img)//512
for lba in [1,total-1]:
    h=bytearray(sector(lba))
    assert h[:8]==b'EFI PART'
    size,stored=u('II',h,12)
    struct.pack_into('<I',h,16,0)
    assert crc(h[:size])==stored
    own,other,first,last=u('QQQQ',h,24)
    assert own==lba and other in (1,total-1) and other!=own
    pe,num,esz,pc=u('QIII',h,72)
    entries=img[pe*512:pe*512+num*esz]
    assert crc(entries)==pc
    assert uuid.UUID(bytes_le=entries[:16])==uuid.UUID('c12a7328-f81f-11d2-ba4b-00a0c93ec93b')
    start,end=u('QQ',entries,32)
    assert first<=start<end<=last
boot=sector(start)
assert boot[510:]==b'\x55\xaa'
bps,spc,res,nf=u('HBHB',boot,11)
fs,rootclus=u('IxxxxI',boot,36)
assert bps==512 and spc==1 and nf==2 and rootclus==2
fat=img[(start+res)*512:(start+res+fs)*512]
fat2=img[(start+res+fs)*512:(start+res+2*fs)*512]
assert fat==fat2
base=start+res+nf*fs
def clus(n):return sector(base+n-2)
def lookup(d,name):
    for pos in range(0,len(d),32):
        e=d[pos:pos+32]
        if e[:11]==name:
            high,=u('H',e,20);low,size=u('HI',e,26)
            return (high<<16)|low,size,e[11]
    raise AssertionError(name)
ec,_,ea=lookup(clus(rootclus),b'EFI        ');assert ea==16
bc,_,ba=lookup(clus(ec),b'BOOT       ');assert ba==16
fc,l,fa=lookup(clus(bc),b'BOOTX64 EFI'); assert fa==32
got=bytearray();seen=set()
while fc<0xffffff8:
    assert fc not in seen and fc>=2
    seen.add(fc);got+=clus(fc);fc,=u('I',fat,fc*4);fc&=0xfffffff
assert l==len(payload) and bytes(got[:l])==payload
assert payload[:2]==b'MZ';pe,=u('I',payload,60);assert payload[pe:pe+4]==b'PE\0\0'
machine,sections=u('HH',payload,pe+4);assert machine==0x8664
optional=pe+24;magic,=u('H',payload,optional);assert magic==0x20b
subsystem,=u('H',payload,optional+68);assert subsystem==10
print('PASS: protective MBR, both GPT CRCs, EFI partition, mirrored FAT, exact BOOTX64.EFI and EFI x64 subsystem')
print('SHA256 IMG:',hashlib.sha256(img).hexdigest())

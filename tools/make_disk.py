#!/usr/bin/env python3
"""Original minimal GPT/FAT32 image writer. Writes a regular image file only."""
import struct, sys, uuid, zlib, pathlib
SECTOR=512
START=2048
PART_SECTORS=131072 # 64 MiB
TOTAL=START+PART_SECTORS+2048
END=START+PART_SECTORS-1
ESP_TYPE=uuid.UUID('c12a7328-f81f-11d2-ba4b-00a0c93ec93b')
DISK_GUID=uuid.UUID('58101001-5272-4f57-8d00-000000000001')
PART_GUID=uuid.UUID('58101001-5272-4f57-8d00-000000000002')
def p(fmt,*args): return struct.pack('<'+fmt,*args)
def crc(data): return zlib.crc32(data)&0xffffffff
def put(buf,off,fmt,*args): struct.pack_into('<'+fmt,buf,off,*args)
def gpt_header(current,other,entry_lba,entries_crc):
    h=bytearray(SECTOR); h[:8]=b'EFI PART'
    put(h,8,'IIIIQQQQ',0x10000,92,0,0,current,other,34,TOTAL-34)
    h[56:72]=DISK_GUID.bytes_le
    put(h,72,'QIII',entry_lba,128,128,entries_crc)
    put(h,16,'I',crc(h[:92])); return h
def dir_entry(name,attr,cluster,size=0):
    e=bytearray(32);e[:11]=name; e[11]=attr
    put(e,20,'H',(cluster>>16)&65535);put(e,26,'HI',cluster&65535,size);return e
def write_image(efi_path,out_path):
    payload=pathlib.Path(efi_path).read_bytes()
    if not payload.startswith(b'MZ') or len(payload)>4*1024*1024: raise ValueError('not expected EFI executable')
    path=pathlib.Path(out_path)
    if path.exists() and not path.is_file(): raise ValueError('destination must be a regular file')
    with path.open('wb') as f:
        f.truncate(TOTAL*SECTOR)
        def sector(lba,bytes_):
            if lba<0 or lba*SECTOR+len(bytes_)>TOTAL*SECTOR: raise ValueError('out of range')
            f.seek(lba*SECTOR);f.write(bytes_)
        # protective MBR, without executable BIOS bootstrap.
        mbr=bytearray(SECTOR);mbr[446:462]=p('B3sB3sII',0,b'\0\x02\0',0xEE,b'\xff\xff\xff',1,TOTAL-1);mbr[510:]=b'\x55\xaa'
        sector(0,mbr)
        entries=bytearray(128*128)
        entries[:16]=ESP_TYPE.bytes_le;entries[16:32]=PART_GUID.bytes_le
        put(entries,32,'QQQ',START,END,0);entries[56:78]='SPARROW ESP'.encode('utf-16le')
        c=crc(entries)
        sector(1,gpt_header(1,TOTAL-1,2,c));sector(2,entries)
        sector(TOTAL-33,entries);sector(TOTAL-1,gpt_header(TOTAL-1,1,TOTAL-33,c))
        # FAT32: single-sector clusters, 32 reserved sectors, two FAT copies.
        reserved=32;fats=2;fat_size=1024
        clusters=PART_SECTORS-reserved-fats*fat_size
        assert clusters>=65525 and (clusters+2)*4<=fat_size*SECTOR
        first_data=START+reserved+fats*fat_size
        boot=bytearray(SECTOR);boot[:3]=b'\xeb\x58\x90';boot[3:11]=b'SPARROW '
        put(boot,11,'HBHBHHBHHHII',SECTOR,1,reserved,fats,0,0,0xf8,0,63,255,START,PART_SECTORS)
        put(boot,36,'IHHIHH',fat_size,0,0,2,1,6)
        boot[64]=0x80;boot[66]=0x29;put(boot,67,'I',0x53505730)
        boot[71:82]=b'SPARROW OS ';boot[82:90]=b'FAT32   ';boot[510:]=b'\x55\xaa'
        sector(START,boot);sector(START+6,boot)
        fs=bytearray(SECTOR);put(fs,0,'I',0x41615252);put(fs,484,'I',0x61417272)
        count=(len(payload)+SECTOR-1)//SECTOR
        put(fs,488,'II',clusters-3-count,5+count);put(fs,508,'I',0xaa550000)
        sector(START+1,fs);sector(START+7,fs)
        fat=bytearray(fat_size*SECTOR)
        for cluster,value in [(0,0x0ffffff8),(1,0x0fffffff),(2,0x0fffffff),(3,0x0fffffff),(4,0x0fffffff)]:
            put(fat,cluster*4,'I',value)
        for i in range(count):put(fat,(5+i)*4,'I',0x0fffffff if i==count-1 else 6+i)
        sector(START+reserved,fat);sector(START+reserved+fat_size,fat)
        def cluster(n,data): sector(first_data+n-2,data)
        root=dir_entry(b'SPARROW OS ',8,0)+dir_entry(b'EFI        ',16,3)
        efi=dir_entry(b'.          ',16,3)+dir_entry(b'..         ',16,0)+dir_entry(b'BOOT       ',16,4)
        bootdir=dir_entry(b'.          ',16,4)+dir_entry(b'..         ',16,3)+dir_entry(b'BOOTX64 EFI',32,5,len(payload))
        cluster(2,root);cluster(3,efi);cluster(4,bootdir)
        for i in range(count):cluster(5+i,payload[i*SECTOR:(i+1)*SECTOR])
    print(f'Created {path} ({path.stat().st_size} bytes), GPT/FAT32 UEFI x64')
if __name__=='__main__':
    if len(sys.argv)!=3:raise SystemExit('make_disk.py BOOTX64.EFI output.img')
    write_image(sys.argv[1],sys.argv[2])

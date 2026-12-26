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
def gpt_header(current,other,entry_lba,entries_crc,media=False):
    h=bytearray(SECTOR); h[:8]=b'EFI PART'
    put(h,8,'IIIIQQQQ',0x10000,92,0,0,current,other,34,TOTAL-34)
    h[56:72]=(uuid.UUID('58101001-5272-4f57-8d00-000000000007') if media==3 else uuid.UUID('58101001-5272-4f57-8d00-000000000005') if media==2 else uuid.UUID('58101001-5272-4f57-8d00-000000000003') if media else DISK_GUID).bytes_le
    put(h,72,'QIII',entry_lba,128,128,entries_crc)
    put(h,16,'I',crc(h[:92])); return h
def dir_entry(name,attr,cluster,size=0):
    e=bytearray(32);e[:11]=name; e[11]=attr
    put(e,20,'H',(cluster>>16)&65535);put(e,26,'HI',cluster&65535,size);return e
def long_entries(name,short):
    units=list(struct.unpack('<'+'H'*(len(name.encode('utf-16le'))//2),name.encode('utf-16le')))
    assert 0<len(units)<=255
    count=(len(units)+12)//13
    if len(units)<count*13:units += [0]+[0xffff]*(count*13-len(units)-1)
    c=0
    for ch in short:c=(((c&1)<<7)+(c>>1)+ch)&255
    result=bytearray()
    for order in range(count,0,-1):
        e=bytearray(32);e[0]=order|(0x40 if order==count else 0);e[11]=0xf;e[13]=c
        for off,val in zip((1,3,5,7,9,14,16,18,20,22,24,28,30),units[(order-1)*13:order*13]):put(e,off,'H',val)
        result+=e
    return result
def write_image(efi_path,out_path,media=False):
    payload=b'' if media else pathlib.Path(efi_path).read_bytes()
    if not media and (not payload.startswith(b'MZ') or len(payload)>4*1024*1024): raise ValueError('not expected EFI executable')
    app_dir=pathlib.Path(efi_path).parent
    if media==3:
        extra=[(b'USB     TXT',b'SPARROW USB DATA MEDIA\r\nREAD ONLY TEST\r\n'+b'0011223344556677'*40),(b'USBAPP  SPX',(app_dir/'usb.spx').read_bytes())]
    elif media==2:
        extra=[(b'NVME    TXT',b'SPARROW NVME DATA MEDIA\r\nREAD ONLY TEST\r\n'+b'FEDCBA9876543210'*40),(b'NVMEAPP SPX',(app_dir/'nvme.spx').read_bytes())]
    elif media:
        extra=[(b'MEDIA   TXT',b'SPARROW SATA DATA MEDIA\r\nREAD ONLY TEST\r\n'+b'0123456789ABCDEF'*40),(b'DISKAPP SPX',(app_dir/'disk.spx').read_bytes())]
    else:
        extra=[(b'README  TXT',b'SPARROW OS BOOT DISK\r\nNATIVE SATA READ ONLY\r\n'),(b'HELLO   SPX',(app_dir/'hello.spx').read_bytes()),(b'CALC    SPX',(app_dir/'calc.spx').read_bytes())]
        extra.append((b"LARGE   TXT",b"Sparrow large document 0123456789\n"*256))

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
        entries[:16]=ESP_TYPE.bytes_le;entries[16:32]=(uuid.UUID('58101001-5272-4f57-8d00-000000000008') if media==3 else uuid.UUID('58101001-5272-4f57-8d00-000000000006') if media==2 else uuid.UUID('58101001-5272-4f57-8d00-000000000004') if media else PART_GUID).bytes_le
        put(entries,32,'QQQ',START,END,0);entries[56:78]='SPARROW ESP'.encode('utf-16le')
        c=crc(entries)
        sector(1,gpt_header(1,TOTAL-1,2,c,media));sector(2,entries)
        sector(TOTAL-33,entries);sector(TOTAL-1,gpt_header(TOTAL-1,1,TOTAL-33,c,media))
        # FAT32: single-sector clusters, 32 reserved sectors, two FAT copies.
        reserved=32;fats=2;fat_size=1024
        clusters=PART_SECTORS-reserved-fats*fat_size
        assert clusters>=65525 and (clusters+2)*4<=fat_size*SECTOR
        first_data=START+reserved+fats*fat_size
        boot=bytearray(SECTOR);boot[:3]=b'\xeb\x58\x90';boot[3:11]=b'SPARROW '
        put(boot,11,'HBHBHHBHHHII',SECTOR,1,reserved,fats,0,0,0xf8,0,63,255,START,PART_SECTORS)
        put(boot,36,'IHHIHH',fat_size,0,0,2,1,6)
        boot[64]=0x80;boot[66]=0x29;put(boot,67,'I',0x53505730)
        boot[71:82]=b'SPARROW USB' if media==3 else b'SPARROW NVM' if media==2 else b'SPARROW MED' if media else b'SPARROW OS ';boot[82:90]=b'FAT32   ';boot[510:]=b'\x55\xaa'
        sector(START,boot);sector(START+6,boot)
        fs=bytearray(SECTOR);put(fs,0,'I',0x41615252);put(fs,484,'I',0x61417272)
        count=(len(payload)+SECTOR-1)//SECTOR
        allocations=[];next_cluster=5+count
        for name,data in extra:
            # Allocate each file in two-sector-stride slots: explicit FAT chains,
            # including fragmented multi-sector files.
            n=(len(data)+SECTOR-1)//SECTOR
            chain=[next_cluster+2*i for i in range(n)]
            next_cluster+=2*n
            allocations.append((name,data,chain))
        # Synthetic data media: two nested directories. The LFN chain of the
        # first report deliberately spans two noncontiguous directory clusters.
        dirs=[];long_files=[]
        if media:
            work,report_a,report_b=next_cluster,next_cluster+2,next_cluster+5
            next_cluster+=7
            for alias,longname,data in [
                (b'NOTES   TXT','Quarterly notes.txt',b'QUARTERLY NOTES: 42 HOURS\n'),
                (b'RUSREP  TXT','Отчёт за месяц.txt',b'MONTHLY TOTAL: 12345\n'),
                (b'SOURCE  C  ','Example source.c',b'int main(){return 6*7;}\n')]:
                long_files.append((alias,longname,data,next_cluster))
                next_cluster+=1
            dirs=[(work,0x0fffffff),(report_a,report_b),(report_b,0x0fffffff)]
        put(fs,488,'II',clusters-3-count-sum(len(chain) for _,_,chain in allocations)-len(dirs)-len(long_files),next_cluster);put(fs,508,'I',0xaa550000)
        sector(START+1,fs);sector(START+7,fs)
        fat=bytearray(fat_size*SECTOR)
        for cluster,value in [(0,0x0ffffff8),(1,0x0fffffff),(2,0x0fffffff),(3,0x0fffffff),(4,0x0fffffff)]:
            put(fat,cluster*4,'I',value)
        for i in range(count):put(fat,(5+i)*4,'I',0x0fffffff if i==count-1 else 6+i)
        for _,_,chain in allocations:
            for j,n in enumerate(chain):put(fat,n*4,'I',chain[j+1] if j+1<len(chain) else 0x0fffffff)
        for n,value in dirs:put(fat,n*4,'I',value)
        for _,_,_,n in long_files:put(fat,n*4,'I',0x0fffffff)
        sector(START+reserved,fat);sector(START+reserved+fat_size,fat)
        def cluster(n,data): sector(first_data+n-2,data)
        root=dir_entry(b'SPARROW USB' if media==3 else b'SPARROW NVM' if media==2 else b'SPARROW MED' if media else b'SPARROW OS ',8,0)
        if not media:root+=dir_entry(b'EFI        ',16,3)
        for name,data,chain in allocations:root+=dir_entry(name,32,chain[0],len(data))
        if media:
            root+=long_entries('Work files',b'WORKFILE   ')+dir_entry(b'WORKFILE   ',16,work)
            wd=dir_entry(b'.          ',16,work)+dir_entry(b'..         ',16,0)
            wd+=long_entries('Monthly reports',b'REPORTS    ')+dir_entry(b'REPORTS    ',16,report_a)
            cluster(work,wd)
            rd=dir_entry(b'.          ',16,report_a)+dir_entry(b'..         ',16,work)
            # Deleted slots leave the final slot for the first LFN record.
            rd+=bytes([0xe5])+bytes(31)
            rd+=(bytes([0xe5])+bytes(31))*12
            records=bytearray()
            for alias,longname,data,n in long_files:
                records+=long_entries(longname,alias)+dir_entry(alias,32,n,len(data))
                cluster(n,data)
            rd+=records
            assert len(rd)>512 and len(rd)<=1024
            cluster(report_a,rd[:512]);cluster(report_b,rd[512:])
        efi=dir_entry(b'.          ',16,3)+dir_entry(b'..         ',16,0)+dir_entry(b'BOOT       ',16,4)
        bootdir=dir_entry(b'.          ',16,4)+dir_entry(b'..         ',16,3)+dir_entry(b'BOOTX64 EFI',32,5,len(payload))
        cluster(2,root)
        if not media:
            cluster(3,efi);cluster(4,bootdir)
            for i in range(count):cluster(5+i,payload[i*SECTOR:(i+1)*SECTOR])
        for _,data,chain in allocations:
            for j,n in enumerate(chain):cluster(n,data[j*SECTOR:(j+1)*SECTOR])
    print(f'Created {path} ({path.stat().st_size} bytes), GPT/FAT32 UEFI x64')
if __name__=='__main__':
    if len(sys.argv) not in (3,4) or (len(sys.argv)==4 and sys.argv[3] not in ('--media','--nvme','--usb')):raise SystemExit('make_disk.py BOOTX64.EFI output.img [--media|--nvme|--usb]')
    write_image(sys.argv[1],sys.argv[2],3 if '--usb' in sys.argv else 2 if '--nvme' in sys.argv else 1 if '--media' in sys.argv else 0)

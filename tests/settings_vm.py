#!/usr/bin/env python3
"""VM-only acceptance test. Every write targets a fresh regular synthetic file.
The boot image uses QEMU snapshot=on; no physical disks are referenced."""
import tempfile,pathlib,subprocess,shutil,os,json,time,select,hashlib,struct,zlib
r=pathlib.Path(__file__).resolve().parents[1]
qemu=os.environ.get('QEMU_BIN','qemu-system-x86_64')
ovmf=pathlib.Path(os.environ.get('OVMF_DIR','/usr/share/OVMF'))
lab=pathlib.Path(os.environ['SETTINGS_LAB_IMAGE']).resolve()
normal=r/'build/SparrowOS-0.23.img'
def read_obj(p,timeout=10):
    data=b'';end=time.monotonic()+timeout
    while time.monotonic()<end:
        if not select.select([p.stdout],[],[],max(0,end-time.monotonic()))[0]:break
        b=p.stdout.read(1)
        if not b:raise RuntimeError('QMP disconnected')
        data+=b
        if data.endswith(b'\n'):return json.loads(data)
    raise RuntimeError('QMP timeout')
def qmp(p,req):
    p.stdin.write(json.dumps(req).encode()+b'\n');p.stdin.flush()
    while True:
        reply=read_obj(p)
        if 'error' in reply:raise RuntimeError(reply['error'])
        if 'return' in reply:return reply['return']
def key(p,*keys):
    qmp(p,{'execute':'send-key','arguments':{'keys':[{'type':'qcode','data':k} for k in keys],'hold-time':30}})
    time.sleep(.15)
def wait(p,serial,token):
    end=time.monotonic()+80
    while time.monotonic()<end:
        if p.poll() is not None:raise RuntimeError('VM exited')
        d=serial.read_bytes() if serial.exists() else b''
        if token in d:return
        time.sleep(.1)
    raise RuntimeError(f'Missing {token!r}: {d[-2000:]!r}')
def digest(p):return hashlib.sha256(p.read_bytes()).hexdigest()
before={p:digest(p) for p in (lab,normal)}
with tempfile.TemporaryDirectory(prefix='sparrow-settings-lab-') as td:
    t=pathlib.Path(td)
    fixture=t/'settings.img'; original=bytearray(2048*512);tag=b'SPARROW SETTINGS LAB V023';original[:len(tag)]=tag
    fixture.write_bytes(original)
    def run(label,boot,expect,disk=fixture,theme=None,persist=False,wrong_serial=False,actions=()):
        assert boot in (lab,normal) and boot.is_file()
        if disk is not None: assert disk.is_file() and disk.parent==t
        v=t/(label+'-vars.fd');shutil.copyfile(ovmf/'OVMF_VARS_4M.fd',v);serial=t/(label+'.log')
        cmd=[qemu,'-machine','q35','-accel','tcg','-m','256','-cpu','qemu64','-smp','1',
             '-drive',f'if=pflash,format=raw,readonly=on,file={ovmf/"OVMF_CODE_4M.fd"}',
             '-drive',f'if=pflash,format=raw,file={v}',
             '-drive',f'if=none,id=bootdisk,format=raw,snapshot=on,file={boot}',
             '-device','ide-hd,drive=bootdisk,bus=ide.0,bootindex=1,model=SPARROW TEST HDD']
        if disk is not None:
            cmd+=['-drive',f'if=none,id=settings,format=raw,file={disk}', '-device','ide-hd,drive=settings,bus=ide.1,model=SPARROW SETTINGS LAB,serial='+('WRONG-SERIAL' if wrong_serial else 'SPARROW-SETTINGS-023')]
        cmd+=['-display','none','-vga','std','-net','none','-serial',f'file:{serial}','-qmp','stdio','-no-reboot']
        if os.environ.get('QEMU_DATA'):cmd.extend(['-L',os.environ['QEMU_DATA']])
        with (r/'build'/('settings-'+label+'-qemu.log')).open('wb') as l:
            p=subprocess.Popen(cmd,stdin=subprocess.PIPE,stdout=subprocess.PIPE,stderr=l,bufsize=0)
            try:
                read_obj(p,15);qmp(p,{'execute':'qmp_capabilities'})
                wait(p,serial,b'SPARROW: DESKTOP READY');wait(p,serial,expect)
                key(p,'f10');wait(p,serial,b'VIEW 9')
                if theme:
                    key(p,theme);wait(p,serial,b'SETTINGS SAVE: PASS' if persist else b'SETTINGS SAVE: SESSION ONLY')
                time.sleep(.35)
                qmp(p,{'execute':'screendump','arguments':{'filename':str(r/'build'/('settings-'+label+'.ppm'))}})
                for command,marker in actions:
                    if command.startswith('@editor:'):
                        start=len(serial.read_bytes())
                        for c in command[8:]:
                            shifted={'(': '9', ')':'0', '{':'bracket_left', '}':'bracket_right', '+':'equal', '*':'8'}
                            if c in shifted:key(p,'shift',shifted[c])
                            else:key(p,{' ':'spc','~':'ret',';':'semicolon','=':'equal','-':'minus'}.get(c,c))
                        key(p,'ctrl','s')
                    else:
                        key(p,'f2');start=len(serial.read_bytes())
                        for c in command:
                            key(p,'spc' if c==' ' else 'dot' if c=='.' else 'slash' if c=='/' else c)
                        key(p,'ret')
                    end=time.monotonic()+35
                    while time.monotonic()<end:
                        if marker in serial.read_bytes()[start:]:break
                        time.sleep(.15)
                    else:raise RuntimeError(f'Missing {marker!r}: {serial.read_bytes()[start:][-1000:]!r}')
                if actions:
                    time.sleep(.35)
                    qmp(p,{'execute':'screendump','arguments':{'filename':str(r/'build'/('archive-'+label+'.ppm'))}})
                qmp(p,{'execute':'quit'});p.wait(10)
                (r/'build'/('serial-settings-'+label+'.log')).write_bytes(serial.read_bytes())
            finally:
                if p.poll() is None:p.terminate();p.wait(10)
    if os.environ.get('LARGE_VM_ONLY')=='1':
        data=b'Sparrow large document 0123456789\n'*256
        run('large-save',lab,b'SETTINGS LAB: EMPTY',actions=[
            ('formatram',b'RAM FORMAT PLAN:'),('confirmram',b'RAM FORMAT: PASS'),
            ('fatimport 1 big.txt /large.txt',b'PATH IMPORT: PASS'),
            ('edit big.txt',b'EDITOR OPEN: PASS'),('@editor:a',b'EDITOR SAVE: PASS'),
            ('ramsave',b'VM ARCHIVE SAVE: PASS'),
            ('edit big.txt',b'EDITOR OPEN: PASS'),('@editor:b',b'EDITOR SAVE: PASS'),
            ('ramsave',b'VM ARCHIVE SAVE: PASS'),('edit big.txt',b'EDITOR OPEN: PASS')])
        def check(image,lba,payload):
            i=lba*512
            assert image[i:i+8]==b'SPRFIL03'
            assert struct.unpack_from('<I',image,i+48)[0]==len(payload)
            assert image[i+512:i+512+32768]==payload.ljust(32768,b'\0')
        saved=fixture.read_bytes()
        assert saved[:8192]==original[:8192] and saved[1042*512:]==original[1042*512:]
        check(saved,16,b'a'+data)
        check(saved,529,b'ba'+data)
        for label,prefix in [('latest',b'ba'),('fallback',b'a')]:
            image=bytearray(saved)
            if label=='fallback':image[530*512+5000]^=1
            fixture.write_bytes(image)
            run('large-'+label,lab,b'SETTINGS LAB: EMPTY',actions=[
                ('ramrestore',b'VM ARCHIVE RESTORE: PASS'),
                ('ramread big.txt',prefix+b'Sparrow large'),
                ('edit big.txt',b'EDITOR OPEN: PASS'),('@editor:c',b'EDITOR SAVE: PASS'),
                ('ramsave',b'VM ARCHIVE SAVE: PASS'),('edit big.txt',b'EDITOR OPEN: PASS')])
            check(fixture.read_bytes(),16 if label=='latest' else 529,b'c'+prefix+data)
        old=bytearray(original)
        old[:len(tag)]=b'SPARROW SETTINGS LAB V016'
        fixture.write_bytes(old)
        run('legacy',lab,b'SETTINGS LAB: DISABLED OR ABSENT',theme='3')
        assert fixture.read_bytes()==old and all(digest(p)==sha for p,sha in before.items())
        print('PASS: large import, Ctrl+S, exact bytes after latest and fallback, legacy marker refused, source images unchanged',len(data))
        raise SystemExit(0)
    if os.environ.get('TREE_VM_ONLY')=='1':
        run('tree-save',lab,b'SETTINGS LAB: EMPTY',actions=[
            ('formatram',b'RAM FORMAT PLAN:'),('confirmram',b'RAM FORMAT: PASS'),
            ('rammkdir /work',b'RAM MKDIR: PASS'),('rammkdir /work/src',b'RAM MKDIR: PASS'),('rammkdir /work/empty',b'RAM MKDIR: PASS'),
            ('editnew /work/src/app.c',b'EDITOR NEW: PASS'),('@editor:int main(){return 6*7;}',b'EDITOR SAVE: PASS'),
            ('build /work/src/app.c /work/src/app.spx',b'BUILD: PASS'),
            ('runspx /work/src/app.c /work/src/app.spx',b'SPX RUN: PASS / RESULT: 42'),
            ('ramsave',b'VM ARCHIVE SAVE: PASS'),
            ('ramrmdir /work/empty',b'RAM RMDIR: PASS'),
            ('ramnew /work/note.txt second version',b'RAM CREATE: PASS'),
            ('ramsave',b'VM ARCHIVE SAVE: PASS')])
        saved=fixture.read_bytes()
        assert saved[:16*512]==original[:16*512] and saved[1042*512:]==original[1042*512:]
        assert saved[16*512:16*512+8]==b'SPRFIL03' and saved[529*512:529*512+8]==b'SPRFIL03'
        run('tree-restore',lab,b'SETTINGS LAB: EMPTY',actions=[
            ('ramrestore',b'VM ARCHIVE RESTORE: PASS'),
            ('ramread /work/note.txt',b'second version'),
            ('ramdir /work/empty',b'RAM FILE: DENIED OR FAILED'),
            ('runspx /work/src/app.c /work/src/app.spx',b'SPX RUN: PASS / RESULT: 42'),
            ('ramdir /work/src',b'RAM DIR: PASS')])
        damaged=bytearray(saved);damaged[(529+1)*512+10]^=1;fixture.write_bytes(damaged)
        run('tree-fallback',lab,b'SETTINGS LAB: EMPTY',actions=[
            ('ramrestore',b'VM ARCHIVE RESTORE: PASS'),
            ('ramdir /work/empty',b'RAM DIR: PASS'),
            ('ramread /work/note.txt',b'RAM FILE: DENIED OR FAILED'),
            ('runspx /work/src/app.c /work/src/app.spx',b'SPX RUN: PASS / RESULT: 42'),
            ('ramdir /work',b'RAM DIR: PASS')])
        assert all(digest(p)==sha for p,sha in before.items())
        print('PASS: three fresh VM starts; nested source and native SPX, real result 42; two V3 tree snapshots, empty-folder preservation, latest restored, damaged latest falls back, writes bounded and boot images unchanged')
        raise SystemExit(0)
    if os.environ.get('COMPILER_VM_ONLY')=='1':
        run('compiler-save',lab,b'SETTINGS LAB: EMPTY',actions=[
            ('formatram',b'RAM FORMAT PLAN:'),('confirmram',b'RAM FORMAT: PASS'),
            ('editnew app.c',b'EDITOR NEW: PASS'),('@editor:int main(){return 2*21;}',b'EDITOR SAVE: PASS'),
            ('build app.c app.spx',b'BUILD: PASS'),('runspx app.c app.spx',b'SPX RUN: PASS / RESULT: 42'),
            ('ramsave',b'VM ARCHIVE SAVE: PASS')])
        saved=fixture.read_bytes()
        assert saved[:16*512]==original[:16*512] and saved[529*512:]==original[529*512:]
        run('compiler-restore',lab,b'SETTINGS LAB: EMPTY',actions=[
            ('ramrestore',b'VM ARCHIVE RESTORE: PASS'),
            ('runspx app.c app.spx',b'SPX RUN: PASS / RESULT: 42')])
        assert fixture.read_bytes()==saved and all(digest(p)==h for p,h in before.items())
        print('PASS: native editor/compiler created source and SPX, real result 42, after reboot exact saved package ran again; boot unchanged')
        raise SystemExit(0)
    if os.environ.get('EDITOR_VM_ONLY')=='1':
        run('editor-save',lab,b'SETTINGS LAB: EMPTY',actions=[
            ('formatram',b'RAM FORMAT PLAN:'),('confirmram',b'RAM FORMAT: PASS'),
            ('editnew draft.txt',b'EDITOR NEW: PASS'),('@editor:first draft~second line',b'EDITOR SAVE: PASS'),
            ('ramsave',b'VM ARCHIVE SAVE: PASS')])
        saved=fixture.read_bytes()
        assert saved[:16*512]==original[:16*512] and saved[529*512:]==original[529*512:]
        run('editor-restore',lab,b'SETTINGS LAB: EMPTY',actions=[
            ('ramrestore',b'VM ARCHIVE RESTORE: PASS'),('ramread draft.txt',b'first draft.second line'),
            ('edit draft.txt',b'EDITOR OPEN: PASS')])
        assert fixture.read_bytes()==saved and all(digest(p)==h for p,h in before.items())
        print('PASS: native editor input, multiline Ctrl+S, RAM snapshot, new VM restores exact text and opens editor; boot unchanged')
        raise SystemExit(0)
    run('default-readonly',normal,b'SETTINGS LAB: DISABLED OR ABSENT',theme='3',actions=[('ramrestore',b'VM ARCHIVE: DENIED OR FAILED')])
    assert fixture.read_bytes()==original
    run('save-ocean',lab,b'SETTINGS LAB: EMPTY',theme='3',persist=True,actions=[
        ('formatram',b'RAM FORMAT PLAN:'),('confirmram',b'RAM FORMAT: PASS'),
        ('ramnew note.txt first text',b'RAM CREATE: PASS'),('ramnew other.txt second',b'RAM CREATE: PASS'),
        ('ramsave',b'VM ARCHIVE SAVE: PASS')])
    b=fixture.read_bytes();assert b[:512]==original[:512] and b[1536:16*512]==original[1536:16*512] and b[529*512:]==original[529*512:] and b[16*512:16*512+8]==b'SPRFIL03' and b[512:520]==b'SPRPREF1'
    assert struct.unpack_from('<II',b,524)==(1,2) and zlib.crc32(b[512:1020])==struct.unpack_from('<I',b,1020)[0]
    run('restore-ocean',lab,b'SETTINGS RESTORED: OCEAN',actions=[('ramrestore',b'VM ARCHIVE RESTORE: PASS'),('ramread note.txt',b'first text'),('ramrestore',b'VM ARCHIVE: DENIED OR FAILED'),('ramread other.txt',b'second')])
    assert fixture.read_bytes()==b
    run('save-sunset',lab,b'SETTINGS RESTORED: OCEAN',theme='4',persist=True,actions=[('ramrestore',b'VM ARCHIVE RESTORE: PASS'),('ramedit note.txt revised text',b'RAM EDIT: PASS'),('ramdel other.txt',b'RAM DELETE: PASS'),('ramsave',b'VM ARCHIVE SAVE: PASS')])
    b=fixture.read_bytes();assert b[:512]==original[:512] and b[1536:16*512]==original[1536:16*512] and b[1042*512:]==original[1042*512:] and b[529*512:529*512+8]==b'SPRFIL03'
    assert struct.unpack_from('<II',b,1036)==(2,3) and zlib.crc32(b[1024:1532])==struct.unpack_from('<I',b,1532)[0]
    bad=bytearray(b);bad[1050]^=1;bad[530*512+5]^=1;fixture.write_bytes(bad)
    run('recover-ocean',lab,b'SETTINGS RESTORED: OCEAN',actions=[('ramrestore',b'VM ARCHIVE RESTORE: PASS'),('ramread note.txt',b'first text'),('ramread other.txt',b'second')])
    assert fixture.read_bytes()==bad
    bad[540]^=1;bad[17*512+5]^=1;fixture.write_bytes(bad)
    run('corrupt-fallback',lab,b'SETTINGS LAB: INVALID / SESSION ONLY',theme='2',actions=[('ramrestore',b'VM ARCHIVE: DENIED OR FAILED')])
    assert fixture.read_bytes()==bad
    run('absent-fallback',lab,b'SETTINGS LAB: DISABLED OR ABSENT',disk=None,theme='2')
    fixture.write_bytes(original)
    run('wrong-identity',lab,b'SETTINGS LAB: DISABLED OR ABSENT',theme='3',wrong_serial=True)
    assert fixture.read_bytes()==original
    bad=bytearray(original);bad[0]^=1;fixture.write_bytes(bad)
    run('wrong-marker',lab,b'SETTINGS LAB: DISABLED OR ABSENT',theme='3')
    assert fixture.read_bytes()==bad
assert all(digest(p)==h for p,h in before.items())
print('PASS: default build cannot write settings, lab saves two slots, real new VM restores Ocean, newer record corruption falls back, both corrupt/absent/wrong identity/marker remain session-only; file archive two banks, restored after reboot, nonempty restore rejected, damaged latest snapshot falls back, no writes outside bounded lab sectors; boot images unchanged')

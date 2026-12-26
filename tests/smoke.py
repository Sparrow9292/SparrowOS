#!/usr/bin/env python3
"""Boot original image in external QEMU/OVMF; they aren't part of the OS."""
import json, os, pathlib, shutil, subprocess, tempfile, time, select, re
r=pathlib.Path(__file__).resolve().parents[1]
qemu=os.environ.get('QEMU_BIN','qemu-system-x86_64')
ovmf=pathlib.Path(os.environ.get('OVMF_DIR','/usr/share/OVMF'))
disk_format=os.environ.get('DISK_FORMAT','raw')
disk=r/'build'/('SparrowOS-0.23.vdi' if disk_format=='vdi' else 'SparrowOS-0.23.img')
ram=os.environ.get('TEST_RAM','256')
cpu=os.environ.get('TEST_CPU','qemu64')
firmware=ovmf/'OVMF_CODE_4M.fd';vars_file=ovmf/'OVMF_VARS_4M.fd'
for p in (firmware,vars_file):
    if not p.is_file():raise SystemExit(f'Firmware not found: {p}')
def read_obj(proc,timeout=10):
    data=b'';deadline=time.monotonic()+timeout
    while time.monotonic()<deadline:
        if not select.select([proc.stdout],[],[],max(0,deadline-time.monotonic()))[0]:break
        byte=proc.stdout.read(1)
        if not byte:raise RuntimeError('QMP disconnected')
        data+=byte
        if data.endswith(b'\n'):return json.loads(data)
    raise RuntimeError('QMP timeout')
def qmp(proc,request):
    proc.stdin.write(json.dumps(request).encode()+b'\n');proc.stdin.flush()
    while True:
        reply=read_obj(proc)
        if 'error' in reply:raise RuntimeError(reply['error'])
        if 'return' in reply:return reply['return']
def wait_text(proc,serial,marker,timeout):
    deadline=time.monotonic()+timeout
    while time.monotonic()<deadline:
        if proc.poll() is not None:raise RuntimeError(f'QEMU exited {proc.returncode}')
        data=serial.read_bytes() if serial.exists() else b''
        if marker in data:return data
        time.sleep(.15)
    raise RuntimeError(f'No {marker!r}; serial tail={data[-1000:]!r}')
def key(proc,*keys):
    qmp(proc,{'execute':'send-key','arguments':{'keys':[{'type':'qcode','data':k} for k in keys],'hold-time':30}})
    time.sleep(float(os.environ.get('KEY_DELAY','0.15')))
def type_text(proc,s):
    for c in s:
        if c==' ':key(proc,'spc')
        elif c=='\n':key(proc,'ret')
        elif c=='+':key(proc,'shift','equal')
        elif c=='.':key(proc,'dot')
        elif c=='/':key(proc,'slash')
        else:key(proc,c)
with tempfile.TemporaryDirectory(prefix='sparrow-test-') as tmp:
    t=pathlib.Path(tmp);v=t/'vars.fd';shutil.copyfile(vars_file,v);serial=t/'serial.log'
    nvme_boot=os.environ.get('TEST_NVME_BOOT')=='1'
    usb_boot=os.environ.get('TEST_USB_BOOT')=='1'
    args=[qemu,'-machine','q35','-accel','tcg','-m',ram,'-cpu',cpu,'-smp','1',
          '-drive',f'if=pflash,format=raw,readonly=on,file={firmware}',
          '-drive',f'if=pflash,format=raw,file={v}',
          '-drive',f'if=none,id=bootdisk,format={disk_format},file={disk}']
    if nvme_boot:
        args+=['-device','nvme,drive=bootdisk,serial=SPARROW-NVME-BOOT,bootindex=1']
    elif usb_boot:
        args+=['-device','usb-ehci,id=ehci','-device','usb-storage,drive=bootdisk,bus=ehci.0,port=1,bootindex=1,removable=on']
    else:
        args+=['-device','ide-hd,drive=bootdisk,bus=ide.0,bootindex=1,rotation_rate=7200,model=SPARROW TEST HDD',
               '-drive',f'if=none,id=datadisk,format=raw,snapshot=on,file={r/"build/SparrowMedia-0.23.img"}',
               '-device','ide-hd,drive=datadisk,bus=ide.1,rotation_rate=1,model=SPARROW TEST SSD',
               '-drive',f'if=none,id=nvmedisk,format=raw,snapshot=on,file={r/"build/SparrowNvme-0.23.img"}',
               '-device','nvme,drive=nvmedisk,serial=SPARROW-NVME-TEST',
               '-device','usb-ehci,id=ehci',
               '-drive',f'if=none,id=usbdrive,format=raw,snapshot=on,file={r/"build/SparrowUsb-0.23.img"}',
               '-device','usb-storage,drive=usbdrive,bus=ehci.0,port=1,removable=on']
    args+=['-snapshot','-display','none','-vga','std','-net','none',
          '-serial',f'file:{serial}','-qmp','stdio','-no-reboot']
    if os.environ.get('QEMU_DATA'):args.extend(['-L',os.environ['QEMU_DATA']])
    out=r/'build/qemu.log'
    with out.open('wb') as l:
        proc=subprocess.Popen(args,stdin=subprocess.PIPE,stdout=subprocess.PIPE,stderr=l,bufsize=0)
        try:
            read_obj(proc,15);qmp(proc,{'execute':'qmp_capabilities'})
            wait_text(proc,serial,b'SPARROW: DESKTOP READY',100)
            if nvme_boot or usb_boot:
                kind='usb' if usb_boot else 'nvme'
                device=b'DISK 1 USB MASS STORAGE / GPT FAT32' if usb_boot else b'DISK 1 NVME SSD / GPT FAT32'
                for marker in (b'SPARROW: BLOCK DRIVERS READY',b'BLOCK DEVICES: 1',device,b'SPARROW: USER PREEMPTION PASS'):
                    wait_text(proc,serial,marker,15)
                key(proc,'f7');wait_text(proc,serial,b'VIEW 6',15)
                qmp(proc,{'execute':'screendump','arguments':{'filename':str(r/'build'/f'{kind}-boot.ppm')}})
                key(proc,'f2');type_text(proc,'disks\n');time.sleep(.4)
                data=serial.read_bytes()
                amounts=re.findall(rb'SECTORS: [0-9]+   READS: ([0-9]+)',data)
                assert len(amounts)>=2 and int(amounts[-1])>int(amounts[0])>=34,amounts
                key(proc,'f6');key(proc,'h');wait_text(proc,serial,b'APP OUTPUT: HELLO FROM SPARROW APP',20)
                (r/'build'/f'serial-{kind}-boot.log').write_bytes(serial.read_bytes())
                print(f'PASS: UEFI boot from {kind.upper()} only, native GPT/FAT32 after ExitBootServices, root directory and CPL3 SPX application',flush=True)
                raise SystemExit(0)
            qmp(proc,{'execute':'screendump','arguments':{'filename':str(r/'build/desktop.ppm')}})
            wait_text(proc,serial,b'SPARROW: PHYS ALLOCATOR PASS',10)
            wait_text(proc,serial,b'SPARROW: IDT BREAKPOINT PASS',10)
            for marker in (b'SPARROW: OWN GDT TSS PASS',b'SPARROW: IST STACK PASS',b'SPARROW: OWN CR3 ACTIVE',b'SPARROW: VM PROTECTION PASS',b'SPARROW: HARDWARE W-X PASS',b'SPARROW: SCHEDULER PASS',b'SPARROW: USER ISOLATION PASS',b'SPARROW: PROCESS LIFECYCLE PASS',b'SPARROW: USER PREEMPTION PASS'):
                wait_text(proc,serial,marker,10)
            for marker in (b'SPARROW: BLOCK DRIVERS READY',b'BLOCK DEVICES: 4',b'DISK 1 SATA HDD / GPT FAT32',b'DISK 2 SATA SSD / GPT FAT32',b'DISK 3 NVME SSD / GPT FAT32',b'DISK 4 USB MASS STORAGE / GPT FAT32',b'USB STAGE: 0000000000000006'):
                wait_text(proc,serial,marker,15)
            if os.environ.get('TEST_USB_PROBE')=='1':
                (r/'build/serial-usb-probe.log').write_bytes(serial.read_bytes())
                print('PASS: USB enumeration and GPT/FAT32 mount',flush=True)
                raise SystemExit(0)
            registers=qmp(proc,{'execute':'human-monitor-command','arguments':{'command-line':'info registers'}})
            root=re.search(rb'OWN CR3 ROOT ([0-9A-F]+)',serial.read_bytes())
            assert root
            cr3=re.search(r'CR3=([0-9a-fA-F]+)',registers)
            cr0=re.search(r'CR0=([0-9a-fA-F]+)',registers)
            assert cr3 and int(cr3.group(1),16)==int(root.group(1),16)
            assert cr0 and int(cr0.group(1),16)&(1<<16)
            assert re.search(r'TR =0018',registers),registers
            (r/'build/registers.txt').write_text(registers)
            rflags=re.search(r'RFL=([0-9a-fA-F]+)',registers)
            assert rflags and int(rflags.group(1),16)&0x200,registers
            print('PASS: own CR3, GDT, TSS, IST, hardware page protection and enabled IRQs after ExitBootServices',flush=True)
            key(proc,'f2');wait_text(proc,serial,b'VIEW 1',15)
            type_text(proc,'help\n')
            wait_text(proc,serial,b'HELP INFO CLEAR DESKTOP SYSTEM CALC 12+30',20)
            type_text(proc,'calc 12+30\n')
            wait_text(proc,serial,b'RESULT: 42',20)
            type_text(proc,'mem\n');wait_text(proc,serial,b'LIVE ALLOCATIONS: 6',20)
            type_text(proc,'memtest\n');wait_text(proc,serial,b'PAGE ALLOCATOR SELF TEST: PASS',20)
            type_text(proc,'break\n');wait_text(proc,serial,b'BREAKPOINT RETURN: PASS',20)
            type_text(proc,'vmtest\n');wait_text(proc,serial,b'VIRTUAL MEMORY SELF TEST: PASS',20)
            type_text(proc,'isttest\n');wait_text(proc,serial,b'EXCEPTION STACK TEST: PASS',20)
            type_text(proc,'vm\n');wait_text(proc,serial,b'RO / NX / ABSENT FAULTS: 2 / 2 / 2',20)
            wait_text(proc,serial,b'STACK GUARD FAULTS: 14',20)
            type_text(proc,'mem\n')
            deadline=time.monotonic()+15
            while serial.read_bytes().count(b'LIVE ALLOCATIONS: 6')<2:
                if time.monotonic()>deadline:raise RuntimeError('Second memory check missing')
                time.sleep(.1)
            print('PASS: wrote and read real allocated page, checked RO/NX/unmapped faults and seven stack guards, recovered, returned from alternate stack',flush=True)
            qmp(proc,{'execute':'screendump','arguments':{'filename':str(r/'build/terminal.ppm')}})
            print('PASS: live kernel accepts keyboard input and computes 12+30=42',flush=True)
            key(proc,'f3');wait_text(proc,serial,b'VIEW 2',15)
            qmp(proc,{'execute':'screendump','arguments':{'filename':str(r/'build/system.ppm')}})
            print('PASS: keyboard scan-code path changes system view',flush=True)
            # Normal idle has no demo workers: the shell HLT-wakes on timer
            # while worker counters and scheduler switches remain unchanged.
            key(proc,'f2');snap=[]
            for _ in range(2):
                start=len(serial.read_bytes());type_text(proc,'idleinfo\n')
                deadline=time.monotonic()+15
                while time.monotonic()<deadline:
                    fresh=serial.read_bytes()[start:]
                    if b'IDLE SWITCHES:' in fresh:break
                    time.sleep(.1)
                else:raise RuntimeError('No idle statistics')
                assert b'DEMO WORKERS: OFF' in fresh
                snap.append([int(re.search(name+rb': ([0-9]+)',fresh).group(1)) for name in (b'IDLE HLT WAKEUPS',b'IDLE WORK A',b'IDLE WORK B',b'IDLE SWITCHES')])
                time.sleep(.5)
            assert snap[1][0]>snap[0][0] and snap[1][1:]==snap[0][1:],snap
            print('PASS: idle shell HLT wakeups advance, worker work and context switches stay unchanged; demo workers off by default',flush=True)
            key(proc,'f4');wait_text(proc,serial,b'VIEW 3',15)
            qmp(proc,{'execute':'screendump','arguments':{'filename':str(r/'build/tasks.ppm')}})
            key(proc,'p');wait_text(proc,serial,b'WORKERS RESUMED',15)
            key(proc,'p');wait_text(proc,serial,b'WORKERS PAUSED',15)
            qmp(proc,{'execute':'screendump','arguments':{'filename':str(r/'build/tasks-paused.ppm')}})
            key(proc,'p');wait_text(proc,serial,b'WORKERS RESUMED',15)
            key(proc,'f2');type_text(proc,'schedtest\n');wait_text(proc,serial,b'SCHEDULER SELF TEST: PASS',25)
            type_text(proc,'tasks\n');wait_text(proc,serial,b'CONTEXT ERRORS: 0',20)
            data=serial.read_bytes()
            for marker in (rb'TIMER TICKS: ([0-9]+)', rb'CONTEXT SWITCHES: ([0-9]+)',rb'WORKER A: ([0-9]+)',rb'WORKER B: ([0-9]+)'):
                match=re.search(marker,data);assert match and int(match.group(1))>0,marker
            print('PASS: native IRQ clock, non-yielding workers switched, pause/resume, live F4 monitor and terminal scheduler test',flush=True)
            type_text(proc,'usertest\n');wait_text(proc,serial,b'USER ISOLATION TEST: PASS',25)
            type_text(proc,'users\n')
            for marker in (b'USER RUNS: 141',b'SYSTEM CALLS: 291',b'KERNEL READS DENIED: 50',b'USER FAULTS CONTAINED: 89'):
                wait_text(proc,serial,marker,20)
            data=serial.read_bytes()
            a=re.search(rb'PID 1 MARKER: ([0-9]+)',data);b=re.search(rb'PID 2 MARKER: ([0-9]+)',data)
            assert a and b and int(a.group(1))==514 and int(b.group(1))==2052
            key(proc,'f5');wait_text(proc,serial,b'VIEW 4',15)
            qmp(proc,{'execute':'screendump','arguments':{'filename':str(r/'build/users.ppm')}})
            key(proc,'n');wait_text(proc,serial,b'CREATED PID: 140',15)
            key(proc,'n');wait_text(proc,serial,b'CREATED PID: 141',15)
            qmp(proc,{'execute':'screendump','arguments':{'filename':str(r/'build/jobs-ready.ppm')}})
            key(proc,'r');wait_text(proc,serial,b'RAN AND REAPED PID: 140',15)
            key(proc,'s');wait_text(proc,serial,b'CANCELLED PID: 141',15)
            key(proc,'t');wait_text(proc,serial,b'PROCESS LIFECYCLE TEST: PASS',25)
            qmp(proc,{'execute':'screendump','arguments':{'filename':str(r/'build/lifecycle.ppm')}})
            key(proc,'u');wait_text(proc,serial,b'USER PREEMPTION TEST: PASS',25)
            for marker in (b'USER TIMER TICKS: 20',b'USER CR3 SWITCHES: 9',b'PREEMPTION PASSES: 2'):
                wait_text(proc,serial,marker,20)
            data=serial.read_bytes()
            for name in (b'USER A COUNTER',b'USER B COUNTER',b'USER A ADVANCING SLICES',b'USER B ADVANCING SLICES'):
                m=re.search(name+rb': ([0-9]+)',data);assert m and int(m.group(1))>=3,name
            qmp(proc,{'execute':'screendump','arguments':{'filename':str(r/'build/preempt.ppm')}})
            print('PASS: two non-yielding CPL3 loops; IRQ0 advanced 20 ticks; 9 CR3 switches; each advanced in at least 3 slices; restored CPL0 and reaped both spaces',flush=True)
            key(proc,'f2');type_text(proc,'procs\n')
            for marker in (b'PROCESSES CREATED: 276',b'PROCESSES REAPED: 276',b'READY JOBS: 0',b'CANCELLED JOBS: 13',b'LIFECYCLE PASSES: 2'):
                wait_text(proc,serial,marker,20)
            type_text(proc,'mem\n')
            deadline=time.monotonic()+15
            while serial.read_bytes().count(b'LIVE ALLOCATIONS: 6')<3:
                if time.monotonic()>deadline:raise RuntimeError('Lifecycle memory check missing')
                time.sleep(.1)
            type_text(proc,'schedtest\n')
            deadline=time.monotonic()+25
            while serial.read_bytes().count(b'SCHEDULER SELF TEST: PASS')<2:
                if time.monotonic()>deadline:raise RuntimeError('Kernel scheduler did not recover after user timer session')
                time.sleep(.1)
            print('PASS: IRQ0 kernel scheduling and worker progress restored after CPL3 session',flush=True)
            print('PASS: 276 dynamic jobs created and reaped, capacity rejection, fresh zero data, non-LIFO reuse, fault exits and unchanged physical/table allocation counts',flush=True)
            print('PASS: actual CPL3, separate CR3 roots, scalar system calls, hardware supervisor read denial, user fault containment; another process continued',flush=True)
            # Live unified schedule, not merely a bounded diagnostic session.
            key(proc,'f5');key(proc,'b');wait_text(proc,serial,b'BACKGROUND PAIR STARTED',15)
            time.sleep(1.0)
            qmp(proc,{'execute':'screendump','arguments':{'filename':str(r/'build/background.ppm')}})
            key(proc,'f1');time.sleep(.4);key(proc,'f2');time.sleep(.4)
            type_text(proc,'calc 27+15\n')
            wait_text(proc,serial,b'> calc 27+15',20)
            deadline=time.monotonic()+20
            while serial.read_bytes().count(b'RESULT: 42')<2:
                if time.monotonic()>deadline:raise RuntimeError('Keyboard calculation during background missing')
                time.sleep(.1)
            type_text(proc,'bgstat\n');wait_text(proc,serial,b'BG PASSES: 0',20)
            data=serial.read_bytes()
            for name in (b'BG A WORK',b'BG B WORK',b'BG A SLICES',b'BG B SLICES'):
                m=re.search(name+rb': ([0-9]+)',data);assert m and int(m.group(1))>=2,name
            type_text(proc,'bgstop\n');wait_text(proc,serial,b'BACKGROUND STOP / VERIFY: PASS',25)
            wait_text(proc,serial,b'BG PASSES: 1',15)
            data=serial.read_bytes()
            for name in (b'BG MAIN TICKS',b'BG KERNEL A WORK',b'BG KERNEL B WORK'):
                matches=re.findall(name+rb': ([0-9]+)',data);assert matches and int(matches[-1])>0,name
            print('PASS: live kernel GUI accepts keyboard and calculates 42 while two CPL3 jobs and two CPL0 workers share one timer; background stop reclaims memory',flush=True)
            key(proc,'f5');key(proc,'x');wait_text(proc,serial,b'BACKGROUND FAULT TEST STARTED',15)
            time.sleep(1.2)
            qmp(proc,{'execute':'screendump','arguments':{'filename':str(r/'build/background-fault.ppm')}})
            key(proc,'f2');time.sleep(.2);type_text(proc,'bgstat\n')
            wait_text(proc,serial,b'BG FAULTS: 1',20)
            data=serial.read_bytes();m=re.findall(rb'BG B WORK: ([0-9]+)',data);assert m and int(m[-1])>0
            type_text(proc,'bgstop\n');wait_text(proc,serial,b'BG PASSES: 2',25)
            type_text(proc,'procs\n')
            for mark in (b'PROCESSES CREATED: 280',b'PROCESSES REAPED: 280'):
                wait_text(proc,serial,mark,20)
            type_text(proc,'mem\n')
            deadline=time.monotonic()+15
            while serial.read_bytes().count(b'LIVE ALLOCATIONS: 6')<4:
                if time.monotonic()>deadline:raise RuntimeError('Background memory check missing')
                time.sleep(.1)
            print('PASS: background CPL3 #UD removed only its job, other user job and kernel workers progressed, returned both spaces',flush=True)
            key(proc,'f5');time.sleep(.2)
            qmp(proc,{'execute':'screendump','arguments':{'filename':str(r/'build/background-stopped.ppm')}})
            key(proc,'f6');wait_text(proc,serial,b'VIEW 5',15)
            key(proc,'h');wait_text(proc,serial,b'APP OUTPUT: HELLO FROM SPARROW APP',20)
            qmp(proc,{'execute':'screendump','arguments':{'filename':str(r/'build/app-hello.ppm')}})
            key(proc,'c');wait_text(proc,serial,b'APP OUTPUT: CALC RESULT: 42',20)
            wait_text(proc,serial,b'BAD USER POINTERS: 3',15)
            qmp(proc,{'execute':'screendump','arguments':{'filename':str(r/'build/app-calc.ppm')}})
            key(proc,'t');wait_text(proc,serial,b'SPX LOADER TEST: PASS',25)
            for marker in (b'APP LOADED: 6',b'APP FINISHED: 6',b'FORMAT REJECTIONS: 12',b'BAD USER POINTERS: 6',b'APP TIMEOUTS: 1',b'APP FAULTS: 1',b'APP TEST PASSES: 1'):
                wait_text(proc,serial,marker,20)
            qmp(proc,{'execute':'screendump','arguments':{'filename':str(r/'build/app-test.ppm')}})
            key(proc,'f2');type_text(proc,'procs\n')
            for mark in (b'PROCESSES CREATED: 286',b'PROCESSES REAPED: 286'):
                wait_text(proc,serial,mark,20)
            type_text(proc,'mem\n')
            deadline=time.monotonic()+15
            while serial.read_bytes().count(b'LIVE ALLOCATIONS: 6')<5:
                if time.monotonic()>deadline:raise RuntimeError('SPX memory check missing')
                time.sleep(.1)
            print('PASS: independent SPX1 hello and calculator executed in CPL3; 12 malformed packages and six unsafe pointer requests rejected; timer-limited loop and #UD isolated; six apps reaped',flush=True)
            key(proc,'f7');wait_text(proc,serial,b'VIEW 6',15)
            key(proc,'r');wait_text(proc,serial,b'NATIVE DISK READ TEST: PASS',25)
            key(proc,'2');time.sleep(.4)
            qmp(proc,{'execute':'screendump','arguments':{'filename':str(r/'build/storage.ppm')}})
            key(proc,'a');wait_text(proc,serial,b'DISK SPX EXECUTION: PASS',25)
            wait_text(proc,serial,b'APP OUTPUT: LOADED FROM SATA DISK',15)
            qmp(proc,{'execute':'screendump','arguments':{'filename':str(r/'build/storage-app.ppm')}})
            key(proc,'3');time.sleep(.4);key(proc,'a')
            wait_text(proc,serial,b'APP OUTPUT: LOADED FROM NVME SSD',25)
            qmp(proc,{'execute':'screendump','arguments':{'filename':str(r/'build/nvme-app.ppm')}})
            key(proc,'4');time.sleep(.4);key(proc,'a')
            wait_text(proc,serial,b'APP OUTPUT: LOADED FROM USB MEDIA',25)
            key(proc,'f');wait_text(proc,serial,b'FRAGMENT ANALYSIS: 2 CLUSTERS / 2 EXTENTS',20)
            qmp(proc,{'execute':'screendump','arguments':{'filename':str(r/'build/usb-app.ppm')}})
            key(proc,'f2');type_text(proc,'procs\n')
            for mark in (b'PROCESSES CREATED: 289',b'PROCESSES REAPED: 289'):
                wait_text(proc,serial,mark,20)
            print('PASS: SATA HDD, SATA SSD, NVMe and USB mass storage via shared block layer; native GPT/FAT32 fragmented files; three disk-only SPX apps executed',flush=True)
            key(proc,'f2')
            def ram_command(command,marker,screenshot=None):
                key(proc,'f2')
                before=len(serial.read_bytes())
                type_text(proc,command+'\n')
                deadline=time.monotonic()+15
                while time.monotonic()<deadline:
                    if marker in serial.read_bytes()[before:]:break
                    time.sleep(.15)
                else:raise RuntimeError(f'No fresh RAM marker {marker!r}; serial={serial.read_bytes()[before:][-1000:]!r}')
                time.sleep(.4)
                if screenshot:qmp(proc,{'execute':'screendump','arguments':{'filename':str(r/'build'/f'{screenshot}.ppm')}})
            ram_command('confirmram',b'RAM FORMAT: DENIED OR FAILED')
            ram_command('formatram',b'RAM FORMAT PLAN: GPT FAT32 / VOLATILE ONLY','format-plan')
            ram_command('confirmram',b'RAM FORMAT: PASS / EMPTY FAT32 MOUNTED','format-empty')
            ram_command('ramfile',b'RAM SAMPLE: WRITE AND READ PASS','format-sample')
            ram_command('formatram',b'RAM FORMAT PLAN: GPT FAT32 / VOLATILE ONLY')
            ram_command('cancelram',b'RAM FORMAT: CANCELLED','format-cancelled')
            ram_command('ramcheck',b'RAM SAMPLE: READ PASS')
            ram_command('confirmram',b'RAM FORMAT: DENIED OR FAILED')
            ram_command('formatram',b'RAM FORMAT PLAN: GPT FAT32 / VOLATILE ONLY')
            ram_command('confirmram',b'RAM FORMAT: PASS / EMPTY FAT32 MOUNTED','format-repeated')
            ram_command('ramcheck',b'RAM SAMPLE: ABSENT OR FAILED')
            key(proc,'f7');before=len(serial.read_bytes());key(proc,'r')
            deadline=time.monotonic()+20
            while time.monotonic()<deadline:
                if b'NATIVE DISK READ TEST: PASS' in serial.read_bytes()[before:]:break
                time.sleep(.15)
            else:raise RuntimeError('External read regression after RAM format')
            print('PASS: confirmed RAM-only FAT32 format, sample write/read, cancellation preservation, repeat format erases sample, external read regression',flush=True)
            ram_command('ramnew note.txt first text',b'RAM CREATE: PASS','files-created')
            ram_command('ramnew second.txt another',b'RAM CREATE: PASS')
            ram_command('ramnew note.txt duplicate',b'RAM FILE: DENIED OR FAILED')
            ram_command('ramedit note.txt revised text',b'RAM EDIT: PASS')
            ram_command('ramread note.txt',b'revised text','files-edited')
            ram_command('ramdel second.txt',b'RAM DELETE: PASS','files-deleted')
            ram_command('ramread second.txt',b'RAM FILE: DENIED OR FAILED')
            ram_command('ramread note.txt',b'RAM READ: PASS')
            key(proc,'f10');wait_text(proc,serial,b'VIEW 9',15)
            for digit,name in [('2','LIGHT'),('3','OCEAN'),('4','SUNSET'),('5','GRAPHITE'),('1','DARK')]:
                before=len(serial.read_bytes());key(proc,digit)
                deadline=time.monotonic()+10
                while time.monotonic()<deadline:
                    if ('THEME: '+name).encode() in serial.read_bytes()[before:]:break
                    time.sleep(.15)
                else:raise RuntimeError('Missing theme '+name)
                time.sleep(.3)
                qmp(proc,{'execute':'screendump','arguments':{'filename':str(r/'build'/('theme-'+name.lower()+'.ppm'))}})
                if name=='LIGHT':
                    key(proc,'f9');time.sleep(.4)
                    qmp(proc,{'execute':'screendump','arguments':{'filename':str(r/'build/files-light.ppm')}})
                    key(proc,'f10')
            print('PASS: native file create/edit/read/delete, duplicate rejection and preserved other file; five real theme palettes switched by F10',flush=True)
            # New native task manager: exact ready PID termination and
            # protected diagnostic PID rejection; service page lifecycle.
            key(proc,'f11');wait_text(proc,serial,b'VIEW 10',15)
            ram_command('svcstat',b'SERVICE STATE: STOPPED','manager-idle')
            assert b'SERVICE LIVE ALLOCATIONS: 6' in serial.read_bytes()
            ram_command('svctime 3',b'SERVICE TIMEOUT: PASS')
            ram_command('svcindex',b'SERVICE INDEX: PASS','manager-ready')
            assert b'SERVICE FILES: 1 / BYTES: 12' in serial.read_bytes() and b'SERVICE LIVE ALLOCATIONS: 7' in serial.read_bytes()
            ram_command('svchold',b'SERVICE HOLD: PASS','manager-held')
            time.sleep(3.8)
            ram_command('svcstat',b'SERVICE STATE: HELD')
            ram_command('svcstop',b'SERVICE: DENIED OR FAILED')
            ram_command('svcrelease',b'SERVICE RELEASE: PASS')
            time.sleep(3.8)
            ram_command('svcstat',b'SERVICE STATE: STOPPED','manager-auto-stopped')
            assert b'SERVICE STARTS: 1 / STOPS: 1' in serial.read_bytes()
            ram_command('svcindex',b'SERVICE INDEX: PASS','manager-restarted')
            assert b'SERVICE STARTS: 2 / STOPS: 1' in serial.read_bytes()
            ram_command('svcstop',b'SERVICE STOP: PASS')
            assert b'SERVICE STARTS: 2 / STOPS: 2' in serial.read_bytes()
            ram_command('svcstat',b'SERVICE LIVE ALLOCATIONS: 6')
            ram_command('killpid 1',b'PID TERMINATION: DENIED')
            key(proc,'f5');before=len(serial.read_bytes());key(proc,'n')
            deadline=time.monotonic()+15
            while time.monotonic()<deadline:
                match=re.search(rb'CREATED PID: ([0-9]+)',serial.read_bytes()[before:])
                if match:break
                time.sleep(.15)
            else:raise RuntimeError('No new ready PID')
            pid=int(match.group(1));assert pid>=3
            key(proc,'f11');time.sleep(.4)
            qmp(proc,{'execute':'screendump','arguments':{'filename':str(r/'build/manager-pid.ppm')}})
            ram_command(f'killpid {pid}',b'PID TERMINATED: PASS','manager-terminated')
            ram_command(f'killpid {pid}',b'PID TERMINATION: DENIED')
            ram_command('procs',b'PROCESSES CREATED: 290')
            wait_text(proc,serial,b'PROCESSES REAPED: 290',10)
            ram_command('mem',b'LIVE ALLOCATIONS: 6')
            print('PASS: F11 task manager, protected and stale PID rejected, ready PID terminated and reaped; on-demand index allocated one page, active client blocked timeout and stop, release-idle reclaimed page, restart and explicit stop verified',flush=True)
            # Actual native editor: case, punctuation, newline, arrow
            # navigation and Ctrl+S; unsaved close refuses.
            ram_command('editnew code.c',b'EDITOR NEW: PASS')
            type_text(proc,'int ');key(proc,'shift','a');type_text(proc,'nswer ')
            key(proc,'equal');type_text(proc,' 42');key(proc,'semicolon');key(proc,'ret')
            key(proc,'slash');key(proc,'slash');type_text(proc,' test')
            key(proc,'ctrl','s');wait_text(proc,serial,b'EDITOR SAVE: PASS',20)
            time.sleep(.3);qmp(proc,{'execute':'screendump','arguments':{'filename':str(r/'build/editor-created.ppm')}})
            ram_command('ramread code.c',b'int Answer = 42;.// test')
            ram_command('edit code.c',b'EDITOR OPEN: PASS')
            key(proc,'end');key(proc,'left');key(proc,'backspace');key(proc,'3')
            before=len(serial.read_bytes());key(proc,'ctrl','s')
            deadline=time.monotonic()+15
            while time.monotonic()<deadline:
                if b'EDITOR SAVE: PASS' in serial.read_bytes()[before:]:break
                time.sleep(.15)
            else:raise RuntimeError('Second editor save missing')
            time.sleep(.3);qmp(proc,{'execute':'screendump','arguments':{'filename':str(r/'build/editor-edited.ppm')}})
            ram_command('ramread code.c',b'int Answer = 43;.// test')
            ram_command('edit code.c',b'EDITOR OPEN: PASS')
            key(proc,'x');key(proc,'ctrl','q');wait_text(proc,serial,b'EDITOR CLOSE: DENIED / UNSAVED',15)
            ram_command('editnew other.c',b'EDITOR OPEN: DENIED')
            ram_command('editdiscard',b'EDITOR DISCARDED')
            ram_command('ramread code.c',b'int Answer = 43;.// test')
            print('PASS: F12 native editor saved actual multiline mixed-case source, navigation changed 42 to 43, reread exact bytes; dirty close and new file denied, explicit discard retained saved text',flush=True)
            ram_command('fatdir 2 /work files',b'PATH LIST: PASS','path-work')
            ram_command('fatdir 2 /work files/monthly reports',b'PATH LIST: PASS','path-reports')
            assert 'ENTRY: Отчёт за месяц.txt / RUSREP.TXT'.encode() in serial.read_bytes()
            assert b'ENTRY: Quarterly notes.txt / NOTES.TXT' in serial.read_bytes()
            ram_command('fatopen 2 /workfile/reports/quarterly notes.txt',b'QUARTERLY NOTES: 42 HOURS.','path-notes')
            ram_command('fatopen 3 /workfile/reports/rusrep.txt',b'MONTHLY TOTAL: 12345.','path-nvme')
            ram_command('fatopen 4 /workfile/reports/rusrep.txt',b'MONTHLY TOTAL: 12345.','path-usb')
            ram_command('fatdir 2 /workfile/../reports',b'PATH LIST: DENIED OR FAILED')
            ram_command('fatopen 2 /workfile/reports/missing.txt',b'PATH READ: DENIED OR FAILED')
            ram_command('fatimport 2 imported.c /workfile/reports/source.c',b'PATH IMPORT: PASS','path-import')
            ram_command('fatimport 2 imported.c /workfile/reports/source.c',b'PATH IMPORT: DENIED OR FAILED')
            ram_command('ramread imported.c',b'int main(){return 6*7;}.')
            ram_command('edit imported.c',b'EDITOR OPEN: PASS','path-editor')
            key(proc,'ctrl','q')
            ram_command('ramdel imported.c',b'RAM DELETE: PASS')
            print('PASS: native FAT32 nested folders and long names, UTF-8 Cyrillic listing, exact text on SATA/NVMe/USB, traversal and missing files denied, import to RAM and open in native editor, duplicate import denied',flush=True)
            # Actual writable FAT32 directory hierarchy, external import to
            # nested path, existing editor and type-safe removal.
            ram_command('rammkdir /work',b'RAM MKDIR: PASS')
            ram_command('rammkdir /work/src',b'RAM MKDIR: PASS')
            ram_command('rammkdir /work/empty',b'RAM MKDIR: PASS')
            ram_command('ramdir /work',b'RAM DIR: PASS','tree-folders')
            assert b'DIR: SRC' in serial.read_bytes() and b'DIR: EMPTY' in serial.read_bytes()
            ram_command('fatimport 2 /work/src/app.c /workfile/reports/source.c',b'PATH IMPORT: PASS')
            ram_command('ramdir /work/src',b'RAM DIR: PASS','tree-file')
            ram_command('ramread /work/src/app.c',b'int main(){return 6*7;}.')
            ram_command('edit /work/src/app.c',b'EDITOR OPEN: PASS','tree-editor')
            key(proc,'ctrl','q')
            ram_command('ramrmdir /work',b'RAM FILE: DENIED OR FAILED')
            ram_command('ramdel /work/src',b'RAM FILE: DENIED OR FAILED')
            ram_command('ramdel /work/src/app.c',b'RAM DELETE: PASS')
            ram_command('ramrmdir /work/src',b'RAM RMDIR: PASS')
            ram_command('ramrmdir /work/empty',b'RAM RMDIR: PASS')
            ram_command('ramrmdir /work',b'RAM RMDIR: PASS')
            ram_command('ramlist',b'RAM DIRECTORY LISTED')
            print('PASS: native FAT32 folder hierarchy, nested import and editor, empty folder, nonempty/type protection, isolated file/folder removal',flush=True)
            # Source written inside Sparrow Editor, compiled inside kernel,
            # read back from RAM as SPX and executed through existing CPL3 ABI.
            ram_command('editnew calc2.c',b'EDITOR NEW: PASS')
            type_text(proc,'int main');key(proc,'shift','9');key(proc,'shift','0');key(proc,'shift','bracket_left');key(proc,'ret')
            type_text(proc,'int a');key(proc,'equal');type_text(proc,'12');key(proc,'semicolon');key(proc,'ret')
            type_text(proc,'int b');key(proc,'equal');type_text(proc,'30');key(proc,'semicolon');key(proc,'ret')
            type_text(proc,'return a');key(proc,'shift','equal');type_text(proc,'b');key(proc,'semicolon');key(proc,'ret');key(proc,'shift','bracket_right')
            start=len(serial.read_bytes());key(proc,'ctrl','s')
            deadline=time.monotonic()+15
            while time.monotonic()<deadline:
                if b'EDITOR SAVE: PASS' in serial.read_bytes()[start:]:break
                time.sleep(.15)
            else:raise RuntimeError('Compiler source save missing')
            ram_command('build calc2.c calc2.spx',b'BUILD: PASS / SPX BYTES:','compiler-built')
            ram_command('runspx calc2.c calc2.spx',b'SPX RUN: PASS / RESULT: 42','compiler-run42')
            ram_command('build calc2.c calc2.spx',b'BUILD: DENIED')
            ram_command('edit calc2.c',b'EDITOR OPEN: PASS')
            key(proc,'down');key(proc,'end');key(proc,'left');key(proc,'backspace');key(proc,'3')
            start=len(serial.read_bytes());key(proc,'ctrl','s')
            deadline=time.monotonic()+15
            while time.monotonic()<deadline:
                if b'EDITOR SAVE: PASS' in serial.read_bytes()[start:]:break
                time.sleep(.15)
            else:raise RuntimeError('Updated source save missing')
            ram_command('runspx calc2.c calc2.spx',b'RUNSPX: DENIED / BUILD MATCHING SOURCE FIRST')
            ram_command('rebuild calc2.c calc2.spx',b'BUILD: PASS')
            ram_command('runspx calc2.c calc2.spx',b'SPX RUN: PASS / RESULT: 43','compiler-run43')
            ram_command('ramnew bad.c nonsense',b'RAM CREATE: PASS')
            ram_command('build bad.c bad.spx',b'COMPILE: ERROR AT BYTE')
            ram_command('ramnew fake.spx text',b'RAM CREATE: PASS')
            ram_command('runspx calc2.c fake.spx',b'RUNSPX: DENIED')
            ram_command('procs',b'PROCESSES CREATED: 292')
            wait_text(proc,serial,b'PROCESSES REAPED: 292',10)
            ram_command('mem',b'LIVE ALLOCATIONS: 6')
            print('PASS: native editor source compiled into separate SPX1 RAM file, ran actual CPL3 result 42; edited source denied stale binary, explicit rebuild ran 43, duplicate and malformed/fake package refused, both job spaces reaped',flush=True)
            key(proc,'f2')
            gp=os.environ.get('TEST_FAULT','ud')=='gp'
            type_text(proc,'gpfaulttest\n' if gp else 'faulttest\n')
            wait_text(proc,serial,b'VECTOR: 000000000000000D' if gp else b'VECTOR: 0000000000000006',20)
            wait_text(proc,serial,b'ERROR: 000000000000FFF8' if gp else b'ERROR: 0000000000000000',10)
            wait_text(proc,serial,b'RIP: ',10)
            qmp(proc,{'execute':'screendump','arguments':{'filename':str(r/'build/panic.ppm')}})
            if proc.poll() is not None:raise RuntimeError('Unexpected reset')
            print('PASS: deliberate '+('general protection fault with hardware error code' if gp else 'invalid opcode')+' caught; diagnostic panic screen, no reboot',flush=True)
            (r/'build/serial.log').write_bytes(serial.read_bytes())
        finally:
            proc.terminate()
            try:proc.wait(8)
            except subprocess.TimeoutExpired:proc.kill();proc.wait()

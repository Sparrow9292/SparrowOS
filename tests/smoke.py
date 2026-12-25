#!/usr/bin/env python3
"""Boot original image in external QEMU/OVMF; they aren't part of the OS."""
import json, os, pathlib, shutil, subprocess, tempfile, time, select, re
r=pathlib.Path(__file__).resolve().parents[1]
qemu=os.environ.get('QEMU_BIN','qemu-system-x86_64')
ovmf=pathlib.Path(os.environ.get('OVMF_DIR','/usr/share/OVMF'))
disk_format=os.environ.get('DISK_FORMAT','raw')
disk=r/'build'/('SparrowOS-0.6.vdi' if disk_format=='vdi' else 'SparrowOS-0.6.img')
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
    time.sleep(.07)
def type_text(proc,s):
    for c in s:
        if c==' ':key(proc,'spc')
        elif c=='\n':key(proc,'ret')
        elif c=='+':key(proc,'shift','equal')
        else:key(proc,c)
with tempfile.TemporaryDirectory(prefix='sparrow-test-') as tmp:
    t=pathlib.Path(tmp);v=t/'vars.fd';shutil.copyfile(vars_file,v);serial=t/'serial.log'
    args=[qemu,'-machine','q35','-accel','tcg','-m',ram,'-cpu',cpu,'-smp','1',
          '-drive',f'if=pflash,format=raw,readonly=on,file={firmware}',
          '-drive',f'if=pflash,format=raw,file={v}',
          '-drive',f'if=virtio,format={disk_format},file={disk}',
          '-snapshot','-display','none','-vga','std','-net','none',
          '-serial',f'file:{serial}','-qmp','stdio','-no-reboot']
    if os.environ.get('QEMU_DATA'):args.extend(['-L',os.environ['QEMU_DATA']])
    out=r/'build/qemu.log'
    with out.open('wb') as l:
        proc=subprocess.Popen(args,stdin=subprocess.PIPE,stdout=subprocess.PIPE,stderr=l,bufsize=0)
        try:
            read_obj(proc,15);qmp(proc,{'execute':'qmp_capabilities'})
            wait_text(proc,serial,b'SPARROW: DESKTOP READY',100)
            qmp(proc,{'execute':'screendump','arguments':{'filename':str(r/'build/desktop.ppm')}})
            wait_text(proc,serial,b'SPARROW: PHYS ALLOCATOR PASS',10)
            wait_text(proc,serial,b'SPARROW: IDT BREAKPOINT PASS',10)
            for marker in (b'SPARROW: OWN GDT TSS PASS',b'SPARROW: IST STACK PASS',b'SPARROW: OWN CR3 ACTIVE',b'SPARROW: VM PROTECTION PASS',b'SPARROW: HARDWARE W-X PASS',b'SPARROW: SCHEDULER PASS',b'SPARROW: USER ISOLATION PASS',b'SPARROW: PROCESS LIFECYCLE PASS'):
                wait_text(proc,serial,marker,10)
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
            key(proc,'f4');wait_text(proc,serial,b'VIEW 3',15)
            qmp(proc,{'execute':'screendump','arguments':{'filename':str(r/'build/tasks.ppm')}})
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
            for marker in (b'USER RUNS: 139',b'SYSTEM CALLS: 289',b'KERNEL READS DENIED: 50',b'USER FAULTS CONTAINED: 89'):
                wait_text(proc,serial,marker,20)
            data=serial.read_bytes()
            a=re.search(rb'PID 1 MARKER: ([0-9]+)',data);b=re.search(rb'PID 2 MARKER: ([0-9]+)',data)
            assert a and b and int(a.group(1))==514 and int(b.group(1))==2052
            key(proc,'f5');wait_text(proc,serial,b'VIEW 4',15)
            qmp(proc,{'execute':'screendump','arguments':{'filename':str(r/'build/users.ppm')}})
            key(proc,'n');wait_text(proc,serial,b'CREATED PID: 138',15)
            key(proc,'n');wait_text(proc,serial,b'CREATED PID: 139',15)
            qmp(proc,{'execute':'screendump','arguments':{'filename':str(r/'build/jobs-ready.ppm')}})
            key(proc,'r');wait_text(proc,serial,b'RAN AND REAPED PID: 138',15)
            key(proc,'s');wait_text(proc,serial,b'CANCELLED PID: 139',15)
            key(proc,'t');wait_text(proc,serial,b'PROCESS LIFECYCLE TEST: PASS',25)
            qmp(proc,{'execute':'screendump','arguments':{'filename':str(r/'build/lifecycle.ppm')}})
            key(proc,'f2');type_text(proc,'procs\n')
            for marker in (b'PROCESSES CREATED: 272',b'PROCESSES REAPED: 272',b'READY JOBS: 0',b'CANCELLED JOBS: 13',b'LIFECYCLE PASSES: 2'):
                wait_text(proc,serial,marker,20)
            type_text(proc,'mem\n')
            deadline=time.monotonic()+15
            while serial.read_bytes().count(b'LIVE ALLOCATIONS: 6')<3:
                if time.monotonic()>deadline:raise RuntimeError('Lifecycle memory check missing')
                time.sleep(.1)
            print('PASS: 272 dynamic jobs created and reaped, capacity rejection, fresh zero data, non-LIFO reuse, fault exits and unchanged physical/table allocation counts',flush=True)
            print('PASS: actual CPL3, separate CR3 roots, scalar system calls, hardware supervisor read denial, user fault containment; another process continued',flush=True)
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

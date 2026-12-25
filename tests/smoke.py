#!/usr/bin/env python3
"""Boot original image in external QEMU/OVMF; they aren't part of the OS."""
import json, os, pathlib, shutil, subprocess, tempfile, time, select
r=pathlib.Path(__file__).resolve().parents[1]
qemu=os.environ.get('QEMU_BIN','qemu-system-x86_64')
ovmf=pathlib.Path(os.environ.get('OVMF_DIR','/usr/share/OVMF'))
disk_format=os.environ.get('DISK_FORMAT','raw')
disk=r/'build'/('SparrowOS-0.2.vdi' if disk_format=='vdi' else 'SparrowOS-0.2.img')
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
            print('PASS: native original kernel reached after ExitBootServices, allocator and own IDT',flush=True)
            key(proc,'f2');wait_text(proc,serial,b'VIEW 1',15)
            type_text(proc,'help\n')
            wait_text(proc,serial,b'HELP INFO CLEAR DESKTOP SYSTEM CALC 12+30',20)
            type_text(proc,'calc 12+30\n')
            wait_text(proc,serial,b'RESULT: 42',20)
            type_text(proc,'mem\n');wait_text(proc,serial,b'LIVE ALLOCATIONS: 0',20)
            type_text(proc,'memtest\n');wait_text(proc,serial,b'PAGE ALLOCATOR SELF TEST: PASS',20)
            type_text(proc,'break\n');wait_text(proc,serial,b'BREAKPOINT RETURN: PASS',20)
            print('PASS: physical allocator, release and exception return through live terminal',flush=True)
            qmp(proc,{'execute':'screendump','arguments':{'filename':str(r/'build/terminal.ppm')}})
            print('PASS: live kernel accepts keyboard input and computes 12+30=42',flush=True)
            key(proc,'f3');wait_text(proc,serial,b'VIEW 2',15)
            qmp(proc,{'execute':'screendump','arguments':{'filename':str(r/'build/system.ppm')}})
            print('PASS: keyboard scan-code path changes system view',flush=True)
            key(proc,'f2')
            gp=os.environ.get('TEST_FAULT','ud')=='gp'
            type_text(proc,'gpfaulttest\n' if gp else 'faulttest\n')
            wait_text(proc,serial,b'VECTOR: 000000000000000D' if gp else b'VECTOR: 0000000000000006',20)
            wait_text(proc,serial,b'ERROR: 000000000000FFFC' if gp else b'ERROR: 0000000000000000',10)
            wait_text(proc,serial,b'RIP: ',10)
            qmp(proc,{'execute':'screendump','arguments':{'filename':str(r/'build/panic.ppm')}})
            if proc.poll() is not None:raise RuntimeError('Unexpected reset')
            print('PASS: deliberate '+('general protection fault with hardware error code' if gp else 'invalid opcode')+' caught; diagnostic panic screen, no reboot',flush=True)
            (r/'build/serial.log').write_bytes(serial.read_bytes())
        finally:
            proc.terminate()
            try:proc.wait(8)
            except subprocess.TimeoutExpired:proc.kill();proc.wait()

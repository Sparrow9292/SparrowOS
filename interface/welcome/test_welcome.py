"""Original dependency-free Chrome CDP smoke test for the actual offline HTML."""
import base64, hashlib, json, os, pathlib, random, socket, struct, subprocess, tempfile, time, urllib.request, urllib.parse
ROOT=pathlib.Path(__file__).parent
HTML=ROOT/'SparrowOS_First_Start.html'
CHROME=pathlib.Path(r'C:\Program Files\Google\Chrome\Application\chrome.exe')
REPORT=[]
EVENTS=[]
def check(value,label):
    if not value: raise AssertionError(label)
    REPORT.append("PASS: "+label)
def wait_for(fn, timeout=12):
    until=time.monotonic()+timeout
    error=None
    while time.monotonic()<until:
        try:
            v=fn()
            if v: return v
        except Exception as e: error=e
        time.sleep(.10)
    raise RuntimeError("timeout: "+str(error))
class Client:
    def __init__(self,url):
        u=urllib.parse.urlparse(url)
        assert u.hostname in ('127.0.0.1','localhost')
        self.sock=socket.create_connection((u.hostname,u.port),timeout=10)
        key=base64.b64encode(os.urandom(16)).decode()
        request=f"GET {u.path} HTTP/1.1\r\nHost: {u.hostname}:{u.port}\r\nUpgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Key: {key}\r\nSec-WebSocket-Version: 13\r\n\r\n"
        self.sock.sendall(request.encode('ascii'))
        self.buf=b''
        while b'\r\n\r\n' not in self.buf: self.buf+=self.sock.recv(4096)
        head,self.buf=self.buf.split(b'\r\n\r\n',1)
        assert head.split(b' ')[1]==b'101',head
        expected=base64.b64encode(hashlib.sha1((key+'258EAFA5-E914-47DA-95CA-C5AB0DC85B11').encode()).digest())
        assert expected in head
        self.id=0
    def read(self,n):
        while len(self.buf)<n:
            x=self.sock.recv(max(n-len(self.buf),4096))
            if not x: raise EOFError("socket closed")
            self.buf+=x
        b,self.buf=self.buf[:n],self.buf[n:]
        return b
    def send_frame(self,payload,opcode=1):
        mask=os.urandom(4);n=len(payload)
        if n<126: header=bytes((128|opcode,128|n))
        elif n<65536: header=bytes((128|opcode,254))+struct.pack('!H',n)
        else: header=bytes((128|opcode,255))+struct.pack('!Q',n)
        self.sock.sendall(header+mask+bytes(v^mask[i%4] for i,v in enumerate(payload)))
    def message(self):
        chunks=[]
        while True:
            a,b=self.read(2);opcode=a&15;n=b&127;fin=a&128
            if n==126:n=struct.unpack('!H',self.read(2))[0]
            elif n==127:n=struct.unpack('!Q',self.read(8))[0]
            mask=self.read(4) if b&128 else None
            p=self.read(n)
            if mask:p=bytes(v^mask[i%4] for i,v in enumerate(p))
            if opcode==8:raise EOFError("websocket closed")
            if opcode==9:self.send_frame(p,10);continue
            if opcode==10:continue
            chunks.append(p)
            if fin:return json.loads(b''.join(chunks))
    def c(self,method,**params):
        self.id+=1;seq=self.id;self.send_frame(json.dumps({'id':seq,'method':method,'params':params}).encode())
        while True:
            m=self.message()
            if m.get('id')==seq:
                if 'error'in m:raise RuntimeError(m['error'])
                return m.get('result',{})
            if 'method'in m:EVENTS.append(m)
    def js(self,code):
        r=self.c('Runtime.evaluate',expression=code,returnByValue=True)
        if 'exceptionDetails' in r:raise RuntimeError(r['exceptionDetails'])
        return r.get('result',{}).get('value')
    def click(self,selector):
        code='(()=>{const e=document.querySelector('+json.dumps(selector)+');if(!e)throw new Error("Missing");e.scrollIntoView({block:"center"});const r=e.getBoundingClientRect();return {x:r.x+r.width/2,y:r.y+r.height/2}})()'
        point=self.js(code)
        self.c('Input.dispatchMouseEvent',type='mousePressed',x=point['x'],y=point['y'],button='left',clickCount=1)
        self.c('Input.dispatchMouseEvent',type='mouseReleased',x=point['x'],y=point['y'],button='left',clickCount=1)
    def key(self,key,code,number):
        self.c('Input.dispatchKeyEvent',type='keyDown',key=key,code=code,windowsVirtualKeyCode=number,nativeVirtualKeyCode=number,text=('\r' if key=='Enter' else ' ' if key==' ' else ''),unmodifiedText=('\r' if key=='Enter' else ' ' if key==' ' else ''))
        self.c('Input.dispatchKeyEvent',type='keyUp',key=key,code=code,windowsVirtualKeyCode=number,nativeVirtualKeyCode=number)
        time.sleep(.15)
    def set_select(self,selector,value):
        self.js('(()=>{const e=document.querySelector('+json.dumps(selector)+');e.value='+json.dumps(value)+';e.dispatchEvent(new Event("change",{bubbles:true}))})()')
    def snap(self,name):
        time.sleep(.35)
        data=self.c('Page.captureScreenshot',format='png',captureBeyondViewport=False)['data']
        (ROOT/name).write_bytes(base64.b64decode(data))
    def nav(self):
        self.c('Page.navigate',url=HTML.as_uri())
        wait_for(lambda:self.js("document.readyState==='complete' && !!document.querySelector('#page-title')"))
    def metrics(self,width,height):
        self.c('Emulation.setDeviceMetricsOverride',width=width,height=height,deviceScaleFactor=1,mobile=False)
    def title(self,word):return word in self.js("document.querySelector('#page-title').textContent")
    def next(self):self.click('[data-action="next"]')
    def back(self):self.click('[data-action="back"]')
def run():
    assert HTML.is_file() and CHROME.is_file()
    profile=tempfile.mkdtemp(prefix='sparrow-welcome-test-')
    cmd=[str(CHROME),'--headless=new','--disable-gpu','--disable-background-networking','--disable-sync','--no-first-run','--no-default-browser-check','--disable-extensions','--disable-component-update','--user-data-dir='+profile,'--remote-debugging-port=0','--window-size=1440,900','about:blank']
    process=subprocess.Popen(cmd,stdout=subprocess.DEVNULL,stderr=subprocess.DEVNULL,creationflags=subprocess.CREATE_NO_WINDOW)
    c=None
    try:
        portfile=pathlib.Path(profile)/'DevToolsActivePort'
        content=wait_for(lambda:portfile.read_text().splitlines() if portfile.exists() else None)
        port=int(content[0])
        entries=wait_for(lambda:json.load(urllib.request.urlopen('http://127.0.0.1:'+str(port)+'/json/list',timeout=2)))
        target=next(x for x in entries if x['type']=='page')
        c=Client(target['webSocketDebuggerUrl'])
        c.c('Page.enable');c.c('Runtime.enable');c.c('Network.enable')
        c.c('Network.setBlockedURLs',urls=['http://*','https://*'])
        c.metrics(1440,900);c.nav()
        time.sleep(1.7)
        check(c.title('ПРИВЕТ') and c.js("document.querySelectorAll('.dot-title svg circle').length")>50,'Russian dot greeting renders')
        logo=ROOT.parent.parent/'Brand'/'Approved'/'SparrowOS-logo.svg'
        if not logo.is_file(): logo=ROOT.parent.parent/'brand'/'SparrowOS-logo.svg'
        approved=logo.read_text(encoding='utf-8-sig').strip()
        check(approved in HTML.read_text(encoding='utf-8-sig'),'approved original SVG embedded byte-for-byte as text')
        check(c.js("document.querySelector('.hero-orb .approved svg').getAttribute('viewBox')")=='0 0 104 104','approved bird visible')
        c.snap('SparrowOS_Welcome_RU.png')
        c.c('Emulation.setEmulatedMedia',features=[{'name':'prefers-reduced-motion','value':'reduce'}])
        c.click('[data-action="switch-lang"]')
        check(c.title('HELLO') and c.js("document.documentElement.lang")=='en','English dot greeting and language')
        c.snap('SparrowOS_Welcome_EN.png')
        c.click('[data-action="switch-lang"]')
        c.js("document.querySelector('[data-action=next]').focus()")
        c.key('Enter','Enter',13)
        check(c.title('Как будем общаться?'),'keyboard Enter starts wizard')
        c.click('[data-language="en"]')
        check(c.title('Let’s choose a language.') and c.js("document.querySelector('[data-language=en]').getAttribute('aria-pressed')")=='true','language card changes live')
        c.click('[data-language="ru"]');c.snap('SparrowOS_Language.png')
        c.next();check(c.title('Где находится'),'region screen')
        c.set_select('#region','gbRegion')
        check(c.js("document.getElementById('timezone').value")== 'tzLondon' and c.js("document.getElementById('layout').value")=='ukLayout','region presets update timezone and keyboard')
        c.set_select('#timezone','tzUTC');c.set_select('#additional','ruLayout')
        c.snap('SparrowOS_Region.png')
        c.back();c.next()
        check(c.js("document.getElementById('timezone').value")=='tzUTC' and c.js("document.getElementById('additional').value")=='ruLayout','back/forward preserves independent selection')
        c.next();c.next();check(c.js("document.getElementById('profile-name').getAttribute('aria-invalid')")=='true','empty profile blocked')
        c.js("document.getElementById('profile-name').focus()")
        c.c('Input.insertText',text='Sparrow Demo')
        check(c.js("document.getElementById('avatar').textContent")=='S','profile avatar updates')
        c.snap('SparrowOS_Profile.png')
        c.key('Enter','Enter',13)
        check(c.title('Вы решаете'),'profile Enter continues')
        check(c.js("Array.from(document.querySelectorAll('[role=switch]')).every(b=>b.getAttribute('aria-checked')==='false')"),'all optional privacy settings disabled by default')
        c.js("document.querySelector('[data-switch=diagnostics]').focus()")
        c.key(' ','Space',32)
        check(c.js("document.querySelector('[data-switch=diagnostics]').getAttribute('aria-checked')")=='true','privacy toggle responds to keyboard Space')
        c.snap('SparrowOS_Privacy.png')
        c.next();check(c.title('Всё готово') and c.js("document.querySelector('.summary-grid').innerText.includes('Sparrow Demo')") and c.js("document.querySelector('.summary-grid').innerText.includes('UTC')"),'review accurately shows the selected profile and time zone')
        c.snap('SparrowOS_Review.png')
        c.next();check(c.title('Sparrow Demo'),'final greeting')
        c.snap('SparrowOS_Complete.png')
        c.click('[data-action="restart"]');check(c.title('ПРИВЕТ'),'restart returns to intro')
        c.next();c.next();check(c.js("document.getElementById('region').value")=='ruRegion','restart resets previous region')
        c.next();check(c.js("document.getElementById('profile-name').value")== '','restart clears profile')
        c.metrics(390,844);c.nav();c.next();c.next();c.next()
        check(c.js("document.documentElement.scrollWidth <= innerWidth && document.getElementById('profile-name').getBoundingClientRect().width>100"),'compact mobile screen stays within viewport')
        c.snap('SparrowOS_Mobile.png')
        c.metrics(1280,720);c.nav();check(c.js("document.documentElement.scrollWidth <= innerWidth"),'1280x720 desktop has no horizontal overflow')
        check(c.js("matchMedia('(prefers-reduced-motion: reduce)').matches"),'reduced motion preference recognized')
        net=[e for e in EVENTS if e.get('method')=='Network.requestWillBeSent' and e.get('params',{}).get('request',{}).get('url','').startswith(('https://','http://'))]
        check(not net,'no outbound HTTP(S) page requests')
        errors=[e for e in EVENTS if e.get('method')=='Runtime.exceptionThrown']
        check(not errors,'no JavaScript runtime exceptions')
    finally:
        if c:
            try:c.c('Browser.close')
            except Exception:pass
            c.sock.close()
        try:process.wait(timeout=8)
        except subprocess.TimeoutExpired:process.terminate();process.wait(timeout=5)
        # A unique test browser profile is left in TEMP for OS cleanup; no existing browser profile is modified.
try:
    run()
except Exception as exc:
    REPORT.append('FAIL: '+str(exc))
    raise
finally:
    (ROOT/'TEST_REPORT.txt').write_text('\n'.join(REPORT)+'\n',encoding='utf-8')
    print('\n'.join(REPORT))

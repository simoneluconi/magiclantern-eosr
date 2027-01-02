"""Walks through every screen of the page with the pretend camera (go build -tags fakecam), checks where the program
goes by itself, and saves a picture of each screen. Needs Python, Node and Chrome or Edge (BROWSER = its path).
  python ui.py PROGRAM OUT"""
import sys,json,time,subprocess,urllib.request,os,tempfile
prog,out=sys.argv[1:3]
here=os.path.dirname(os.path.abspath(__file__)); tmp=tempfile.mkdtemp(); F=os.path.join(tmp,'fake.json')
env=dict(os.environ,WEBCAM_FAKE=F,APPDATA=tmp,XDG_CONFIG_HOME=tmp,HOME=tmp)
def fake(**k):
    with open(F+'.new','w') as f: f.write(json.dumps(k))
    for _ in range(50):
        try: os.replace(F+'.new',F); return
        except PermissionError: time.sleep(.01) # Windows: being read just now
fake(Open='none')
P=subprocess.Popen([prog,'--no-browser'],env=env,stdout=subprocess.PIPE,text=True); U=P.stdout.readline().strip()
def do(w,v=0): urllib.request.urlopen(urllib.request.Request(U+'api/do',json.dumps({'what':w,'value':v}).encode(),{'X-Webcam':'1'}),timeout=5).read()
def state(): return json.load(urllib.request.urlopen(U+'api/state',timeout=5))
bad=0
def want(step,why,t=8):
    global bad
    for _ in range(int(t*10)):
        s=state()
        if s['step']==step and s['why']==why: return s
        time.sleep(.1)
    bad+=1; print('FAIL: wanted',step,why,'got',s['step'],s['why'])
B=subprocess.Popen(['node',os.path.join(here,'shot.mjs'),U,out,'-'],stdin=subprocess.PIPE,stdout=subprocess.PIPE,text=True,bufsize=1)
def shot(name,w=1180,js=''):
    global bad
    time.sleep(1.1) # the page asks once a second
    B.stdin.write('%s:%d%s\n'%(name,w,':'+js if js else '')); B.stdin.flush()
    while True:
        l=B.stdout.readline().strip()
        if l=='shot '+name or not l: break
        if l.startswith('on '): # the screen that the page really shows
            if l[3:]!=state()['step']: bad+=1; print('FAIL:',name,'shows',l[3:],'not',state()['step'])
        else: print('  ',name,l)
def done(): pass
def cable_out(): # after several of them the page says that the connection comes and goes
    fake(Open='none')
    for _ in range(80):
        if state()['step']=='connect': return
        time.sleep(.1)
    want('connect','none')
on=dict(ML=True,Module=True)
fake(Open='none'); want('connect','none'); time.sleep(2); shot('01-connect'); done()
fake(Open='busy'); want('connect','busy'); shot('02-busy'); done()
fake(Open='stuck'); want('connect','stuck'); shot('02b-stuck'); done()
fake(Name='Canon EOS X9'); want('connect','other'); shot('03-other'); done()
fake(Open='permission'); want('connect','permission'); shot('04-permission-linux'); done()
fake(); want('ml','none'); shot('05-no-magic-lantern'); done()
cable_out(); fake(ML=True); want('ml','old',15); shot('06-old-magic-lantern'); done()
cable_out(); fake(ML=True,Files={'ML/MODULES/USBCAM.MO':'x'}); want('ml','off',15); shot('07-module-off'); done()
do('enable'); want('ml','restart'); shot('08-module-restart'); done()
cable_out(); fake(**on,Status={'blocked':'movie'}); want('movie','',15); shot('09-dial'); done()
fake(**on,Status={'blocked':'restart'}); want('movie','restart'); shot('09b-dial-restart'); done()
for n,(b,w) in enumerate((('raw','raw'),('opengate','opengate'),('dci','dci'),('digitalis','digitalis'))):
    fake(**on,Status={'blocked':b}); want('setting',w); shot('1%d-%s'%(n,w)); done()
fake(**on,Status={'blocked':'lid','blockedtext':'Close the lid.'}); want('setting','lid'); shot('13b-other-setting'); done()
fake(**on); want('choose',''); shot('14-choose'); shot('14-choose-phone',420); done()
fake(**on,Status={'usb':'2'}); do('size',2); do('fast',1); time.sleep(.8); shot('15-choose-usb2'); done(); do('size',0); do('fast',0)
fake(**on,Status={'usb':'3'}); do('go'); s=want('live','',20); shot('20-live'); shot('20-live-phone',420); done()
fake(**on,Status={'usb':'2'},Rate=25); do('size',2); do('fast',1); time.sleep(4); print('4K 50 usb2',state()['live'],state()['step']); shot('21-live-usb2'); done()
cable_out(); fake(**on,Status={'setok':'0','fps':'2400'}); do('size',1); want('live','',20); time.sleep(3); print(state()['step']); shot('22-live-rate-fixed'); done()
cable_out(); fake(**on,Status={'setok':'0','blocked':'size','fps':'12000'}); want('setting','size',22); shot('23-size'); done()
cable_out(); fake(**on,Status={'setok':'0','blocked':'crop','fps':'2500'}); want('setting','crop',22); shot('24-crop'); done()
fake(**on); want('live','',20)
cable_out(); fake(**on); s=want('live','',20); print('back to live after the cable:',s and s['prefs'])
fake(**on,Status={'blocked':'movie'}); want('movie','',15); fake(**on); want('live','',20)
cable_out(); fake(Name='Canon EOS X9',**on,Status={'port':'X9.100','name':'EOS X9','sizes':'1600x900:300:200,3200x1800:900:600','rates':'2500','servo':'-1'}); want('live','',20); shot('25-another-camera'); done()
cable_out(); fake(**on); want('live','',20)
for i in range(7): fake(**on,Status={'refused':'x'}); want('ml','refused',15); time.sleep(1.1); fake(**on); want('live','',20); time.sleep(1.1) # old pictures must not use up the browser's connections
for i in range(3): cable_out(); fake(**on); time.sleep(.6)
want('connect','shaky'); shot('26-shaky'); done(); want('live','',20)
do('stop'); want('stopped','',20); shot('30-stopped'); done()
do('start'); want('live','',20)
urllib.request.urlopen(urllib.request.Request(U+'api/quit',b'{}',{'X-Webcam':'1'}))
B.stdin.close(); B.wait(20); bad+=P.wait(20)!=0
print('FAILED' if bad else 'ALL OK')
sys.exit(bad>0)

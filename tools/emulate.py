#!/usr/bin/env python3
"""Runs the tablet build on a PC against a stand-in for AppLoad's qtfb server.

    SYSROOT=~/rm2-sdk/sysroots/cortexa7hf-neon-remarkable-linux-gnueabi tools/emulate.py [out]

Needs qemu-arm and Pillow, and build-rm2/orbiline-rm2. Draws a wall, turns, fills, selects,
moves and exports, and leaves screenshots a0 to a3 and the sketches in `out` (default:
build-rm2/emulated). It has no pen or touch device, so input goes through the window's
events only, and its times say nothing about the tablet. Do not run two at once.
"""
import sys,shutil,math,socket,struct,os,mmap,subprocess,time,select,collections
W,H=1404,1872;SYS=os.environ['SYSROOT']
os.chdir(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
S=sys.argv[1] if len(sys.argv)>1 else 'build-rm2/emulated'
os.makedirs(S,exist_ok=True)
try: os.unlink('/tmp/qtfb.sock')
except FileNotFoundError: pass
open('/dev/shm/qtfb_4242','wb').write(b'\xff'*(W*H*2))
srv=socket.socket(socket.AF_UNIX,socket.SOCK_SEQPACKET);srv.bind('/tmp/qtfb.sock');srv.listen(4)
shutil.rmtree(S+'/sketches',ignore_errors=True)
p=subprocess.Popen(['qemu-arm','-L',SYS,'build-rm2/orbiline-rm2'],env={'QTFB_KEY':'7','ORBILINE_DIR':S+'/sketches'})
conns=[]
for _ in range(2):
    c,_a=srv.accept();m=c.recv(99);assert len(m)==24 and m[0]==0 and struct.unpack_from('<iB',m,4)==(7,0),m
    c.send(struct.pack('<B3xiI12x',0,4242,W*H*2));conns.append(c)
log=collections.Counter()
def pump(t=.0):
    end=time.time()+t
    while True:
        r,_,_=select.select(conns,[],[],max(0,end-time.time()))
        if not r: return
        for c in r:
            m=c.recv(99)
            if not m: return
            log[(conns.index(c),m[0])]+=1
def inp(t,d,x,y,pr=50):
    for c in conns: c.send(struct.pack('<B3xiiiii',4,t,d,int(x),int(y),pr))
    pump(.004)
def shot(n):
    from PIL import Image
    Image.frombytes('L',(W,H),open('/dev/shm/qtfb_4242','rb').read()[::2]).save(f'{S}/{n}.png')
pump(1);print('start',dict(log));log.clear()
def path(pts,pr=50):
    inp(0x20,0,*pts[0],pr)
    for q in pts: inp(0x22,0,*q,pr)
    inp(0x21,0,*pts[-1]);pump(.05)
def seg(a,b,n=30): return [(a[0]+(b[0]-a[0])*i/n,a[1]+(b[1]-a[1])*i/n) for i in range(n+1)]
def tool(i): path([((i+.5)*W/6,H-50)]);pump(.15)
def top(i): path([((i+.5)*W/8,45)]);pump(.3)
def opt(i,n): w=min(W/n,200);path([(W/2+(i+.5-n/2)*w,H-165)]);pump(.15)
shot('a0');path([(600,600)]);pump(1.6)
path(seg((350,500),(1050,504))+seg((1050,504),(1047,1000))+seg((1047,1000),(352,997))+seg((352,997),(351,502)))
top(5);opt(0,6);opt(1,6)
log.clear()
inp(0x10,5,700,400)
for i in range(40): inp(0x12,5,750+i*6,410+i*5);time.sleep(.02)
inp(0x11,5,990,605);pump(1.6)
tool(3);opt(1,5);path([(700,850)]);tool(2);path([(700,850)]);pump(.6);shot('a1')
path(seg((700,850),(850,900),60));pump(.5)
top(6);opt(0,2);pump(1.5);opt(1,2);pump(.5);shot('a2')
top(0);pump(1);shot('a3')
print(dict(log));os.system(f'ls -l {S}/sketches {S}/sketches/exports')
p.terminate();pump(.5);print('exit',p.wait(5),os.listdir(S+'/sketches'))
os.unlink('/dev/shm/qtfb_4242');os.unlink('/tmp/qtfb.sock')

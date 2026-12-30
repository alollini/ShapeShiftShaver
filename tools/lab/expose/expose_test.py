#!/usr/bin/env python3
# expose_test.py SEED N : UX fixer's Expose in the real Mac OS (lab, manual 11): random
# gestures; the window chosen must be in front, a choice given up must leave the same
# screen. POKE=1: every window drawn again at each opening. Needs a session on DISPLAY
# (1024x768), EMU the program's full path, INIT the fragment with its symbols (UX
# fixer's build), NM its nm. Pictures of what differs: in OUT.
import re,subprocess,sys,struct,os,time,random
import numpy as np
from PIL import Image
EMU=os.environ['EMU']; INIT=os.environ['INIT']; NM=os.environ.get('NM','powerpc-apple-macos-nm'); OUT=os.environ.get('OUT','/tmp')
def sh(*a): return subprocess.run(a,capture_output=True,text=True).stdout
pid=int(sh('pgrep','-f','^'+EMU).split()[0])
nm=sh(NM,'-n',INIT)
v={}
for m in re.finditer(r'([0-9a-f]+) [bB] (\S+)',nm): v.setdefault(m.group(2),int(m.group(1),16))
mem=open('/proc/%d/mem'%pid,'rb',0); mem.seek(0x10000000); blob=mem.read(0x10000000)
base=0x10000000+re.search(rb'UXfx\0\x0a\0\0[\0\1]{6}',blob).start()-v['fiche']; del blob
def rd(n,k,s): mem.seek(base+v[n]+k); return mem.read(s)
S=lambda b,o=0: struct.unpack('>h',b[o:o+2])[0]
L=lambda b,o=0: struct.unpack('>i',b[o:o+4])[0]
def fens():
    b=rd('fens',0,92*80); r=[]
    for k in range(80):
        f=b[92*k:92*k+92]
        if L(f): r.append(dict(k=k,prog=S(f,16),ordre=S(f,18),id=L(f,20),doc=f[56],entiere=f[58],nom=f[61:61+f[60]].decode('mac_roman'),r=struct.unpack('>4h',f[28:36])))
        else: r.append(None)
    return r
def progs():
    b=rd('progs',0,52*32); return [dict(k=k,nom=b[52*k+21:52*k+21+b[52*k+20]].decode('mac_roman'),cache=b[52*k+5],quand=L(b,52*k+16)) if b[52*k] else None for k in range(32)]
def shown():
    n=S(rd('nListe',0,2)); l=struct.unpack('>%dh'%n,rd('liste',0,2*n)) if n else (); p=rd('place',0,8*n)
    return [(l[i],struct.unpack('>4h',p[8*i:8*i+8])) for i in range(n)]
g=sh('xwininfo','-root','-tree'); m_=re.search(r'"ShapeShiftShaver.*?1024x768\+-?\d+\+-?\d+\s+\+(-?\d+)\+(-?\d+)',g); X,Y=int(m_.group(1)),int(m_.group(2))
def mv(x,y): sh('xdotool','mousemove',str(X+x),str(Y+y))
def click(x,y): mv(x,y); time.sleep(.15); sh('xdotool','mousedown','1'); time.sleep(.09); sh('xdotool','mouseup','1')
def key(*k): sh('xdotool','key','--delay','60',*k)
def menu(x,y): mv(x,9); time.sleep(.3); sh('xdotool','mousedown','1'); time.sleep(.6); mv(x-10,y); time.sleep(.4); sh('xdotool','mouseup','1')
def shot(name=None):
    p=subprocess.run(['import','-window','root','-crop','1024x768+%d+%d'%(X,Y),'+repage','-depth','8','rgb:-'],capture_output=True).stdout
    a=np.frombuffer(p,np.uint8).reshape(768,1024,3).copy()
    if name: Image.fromarray(a).save(OUT+'/%s.png'%name)
    return a
def diff(a,b): d=(a!=b).any(axis=2); d[:20,700:]=False; return int(d.sum())
def opened(): return rd('exposeAttend',0,1)[0]
def poke():
    w=open('/proc/%d/mem'%pid,'r+b',0)
    for k in range(80): w.seek(base+v['fens']+92*k+58); w.write(b'\0')
def coin(): 
    if os.environ.get('POKE'): poke()
    n=L(rd('fiche',FE,4)); mv(1023,0)
    for i in range(60):
        time.sleep(.05)
        if L(rd('fiche',FE,4))!=n: time.sleep(.35); return True
    return False
o=(8+6+256+1+3)&~3; FE=o+6*4+28+32+8*4
rng=random.Random(int(sys.argv[1])); N=int(sys.argv[2]); bad=0; cnt={}
for t in range(N):
    act=rng.choice(['click']*5+['esc','beside','corner','hideothers','showall','cmdtab','desktop','quick'])
    mv(rng.randrange(100,900),rng.randrange(300,740)); time.sleep(.6)
    note=''
    if act in('click','esc','beside','corner','quick'):
        a=shot()
        if not coin(): note='did not open (reason %d)'%L(rd('fiche',FE+12,4)); 
        else:
            s=shown(); F=fens(); P=progs()
            whole=sum(1 for l,_ in s if F[l]['entiere'])
            if whole<len(s): note+=' not whole: %s'%[F[l]['nom'] for l,_ in s if not F[l]['entiere']]
            if act=='click':
                l,r=rng.choice(s); click((r[1]+r[3])//2,(r[0]+r[2])//2)
                for i in range(40):
                    time.sleep(.05)
                    if not opened(): break
                else: note+=' still open after 2 s'
                time.sleep(.5); F2=fens(); P2=progs(); f=F2[l]; top=max([p for p in P2 if p],key=lambda p:p['quand'])
                first=min([x['ordre'] for x in F2 if x and x['prog']==f['prog'] and x['doc']]) if f else -1
                if not f or top['k']!=f['prog'] or f['ordre']!=first: note+=' WRONG: chose %s of %s, front %s, order %s'%(F[l]['nom'],P[F[l]['prog']]['nom'],top['nom'],f and f['ordre'])
                note+=' -> %s'%F[l]['nom']
            else:
                if act=='esc': key('Escape')
                elif act=='quick': sh('xdotool','key','--delay','4','Escape')
                elif act=='beside': click(6,760)
                else: mv(600,400); time.sleep(.4); mv(1023,0)
                for i in range(40):
                    time.sleep(.05)
                    if not opened(): break
                else: note+=' still open after 2 s'
                mv(600,740); time.sleep(.7); mv(600,741); a2=shot(); d=diff(a,a2)
                if d>300: note+=' SCREEN: %d points differ'%d; Image.fromarray(a).save(OUT+'/bad%d_a.png'%t); Image.fromarray(a2).save(OUT+'/bad%d_b.png'%t)
    elif act=='hideothers': menu(985,43); time.sleep(1.5)
    elif act=='showall': menu(985,59); time.sleep(1.5)
    elif act=='cmdtab': key('super+Tab'); time.sleep(1.2)
    elif act=='desktop': mv(1023,767); time.sleep(2); mv(600,400); time.sleep(.4); mv(1023,767); time.sleep(2)
    if any(w in note for w in('WRONG','SCREEN','still','did not','not whole')): bad+=1
    cnt[act]=cnt.get(act,0)+1
    print(t,act,note,flush=True)
    if not os.path.exists('/proc/%d'%pid): print('EMULATOR GONE'); break
print('done',cnt,'to look at:',bad)

"""Tabla por informe de log.txt: fps, ancho de la escena, dibujos, GPU y tiempos en ms.\nUso: ./venv/bin/python tools/tabla.py <log.txt>"""
import re,sys
c=None;R=[];w=960
for l in open(sys.argv[1],errors='replace'):
    m=re.search(r'(?:screen buffer|\] scene) (\d+)x',l)
    if m: w=int(m[1])
    m=re.search(r'PERF\] frame (\d+): (\d+) fps; work (\d+) us average, (\d+).*?(\d+) draws in (\d+).*fences (\d+) us, swap (\d+) us; gc (\d+) times, (\d+)',l)
    if m: c=dict(f=m[1],fps=m[2],w=w,d=m[5],vgl=int(m[6])/1e3,fen=int(m[7])/1e3,swap=int(m[8])/1e3,gc=int(m[10])/1e3);R.append(c)
    if not c: continue
    for k,p in(('gpu',r'GPU\] busy (\d+)%'),('cpuF',r'of those, (\d+) us running'),('fin',r'\[STAGE\] +(\d+) us.*FinishFrame'),('fis',r'\[STAGE\] +(\d+) us.*Physics2DFixed'),('late',r'\[STAGE\] +(\d+) us.*BehaviourLateUpdate'),('upd',r'\[STAGE\] +(\d+) us.*BehaviourUpdate '),('spr',r'(\d+) sprites per frame'),('paso',r'physics step (\d+)')):
        m=re.search(p,l)
        if m: c[k]=int(m[1])/(1e3 if k in('cpuF','fin','fis','late','upd') else 1)
    m=re.search(r'\[CPU\] per frame:(.*)',l)
    if m:
        t=[int(x)/1e3 for x in re.findall(r'\) (\d+) us',m[1])]
        if t: c['main']=t[0]; c['ren']=max(t[1:] or [0])
print('cuadro  fps ancho draws gpu% fence swap | fin cpuF fis late upd | main render vgl gc paso')
for c in R:
    if int(c['d'])<45: continue
    g=lambda k:c.get(k,0)
    print(f"{c['f']:>6}{c['fps']:>5}{c['w']:>6}{c['d']:>6}{g('gpu'):5.0f}{c['fen']:6.1f}{c['swap']:5.1f} |{g('fin'):6.1f}{g('cpuF'):6.1f}{g('fis'):5.1f}{g('late'):5.1f}{g('upd'):5.1f} |{g('main'):6.1f}{g('ren'):6.1f}{c['vgl']:5.1f}{c['gc']:5.0f}{g('paso'):4.0f}")

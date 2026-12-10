import numpy as np
from scipy.signal import lfilter, firwin, freqz
from scipy.linalg import solveh_banded
def db(x): return 20*np.log10(np.maximum(np.abs(x),1.e-16))
def core(x,F):
    h=np.pi*35/F
    u=z=prev=0.
    y=np.empty_like(x)
    for i,a in enumerate(x):
        c=u+h*(a+prev-u-.24*u**3)
        for j in range(3):
            u-=(u*(1+h)+.24*h*u**3-c)/(1+h+.72*h*u*u)
        z=((1-h)*z+h*(a+prev))/(1+h)
        y[i]=a+.08*(z-u-.24*u**3)
        prev=a
    return y
def valve(x,F,mix=.12):
    rho=.55; s=.65
    p=np.maximum(0,1+s*x/(1+1.5*rho))
    for _ in range(6):
        p=np.maximum(0,p-(p+rho*(p**1.5-1)-1-s*x)/(1+1.5*rho*np.sqrt(p)))
    e=mix*((p**1.5-1)*(1+1.5*rho)/(1.5*s)-x)
    k=np.tan(np.pi*4/F)
    return x+lfilter([1/(1+k),-1/(1+k)],[1,(k-1)/(1+k)],e)
F=48000
for f in [50,1000]:
    for level in [-18,-6,0]:
        x=10**(level/20)*np.sin(2*np.pi*f*np.arange(2*F)/F)
        y=valve(core(x,F),F)
        a=np.abs(np.fft.rfft(y[-F:]))*2/F
        print('line',f,level,np.round([db(a[f])-level,db(a[2*f]/a[f]),db(a[3*f]/a[f])],5))
def svf(x,g,k):
    b=l=0.
    for a in x:
        v=(b+g*(a-l))/(1+g*(g+k))
        w=l+g*v
        b,l=2*v-b,2*w-l
        yield v,w
for fs in [44100,48000,96000,192000]:
    err=0.
    for fc in [10,200,400,16000,.475*fs]:
        for q in [.2,.7,5]:
            for gain in [-18,-5,0,5,18]:
                A=10**(gain/40)
                k=1/(A*q); g=np.tan(np.pi*fc/fs)
                z=np.exp(-2j*np.pi*fc/fs)
                p=(1-z)/(g*(1+z))
                err=max(err,abs(db(1+(A*A-1)*k*p/(1+k*p+p*p))-gain))
    print('bell',fs,err)
x=np.random.default_rng(5).normal(size=48000)
v=np.array(list(svf(x,np.tan(np.pi*400/F),1/.7)))[:,0]
print('zero',np.max(abs(x+0*v-x)),'peak bp',max(abs(v)))
def bridge(b):
    n=len(b)-4
    # b = last two valid, clipped run, first two valid, polarity positive
    ab=np.zeros((3,n)); ab[2]=6; ab[1,1:]=-4; ab[0,2:]=1
    r=np.zeros(n)
    r[0]+=4*b[1]-b[0]; r[-1]+=4*b[-2]-b[-1]
    if n>1: r[1]-=b[1]; r[-2]-=b[-2]
    return np.clip(solveh_banded(ab,r),b[2:-2],2*b[2:-2])
def test(x,T):
    u=np.clip(x,-T,T); y=u.copy()
    edges=np.flatnonzero(np.diff(np.r_[False,abs(u)==T,False]))
    lengths=[]
    for a,b in edges.reshape(-1,2):
        if a<2 or b+2>len(x) or b-a<3 or b-a>cap: continue
        if np.any(abs(u[[a-2,a-1,b,b+1]])>=T) or np.any(u[a:b]!=u[a]):continue
        s=np.sign(u[a]); y[a:b]=s*bridge(s*u[a-2:b+2]); lengths.append(b-a)
    print('oracle',len(lengths),max(lengths,default=0),round(db(np.linalg.norm(x-u)/np.linalg.norm(x-y)),3))
t=np.arange(F)/F
for cap in [96,288]:
 for f in [50,200,1000,5000]: test(np.sin(2*np.pi*f*t+.27),.8)
test(.7*np.sin(2*np.pi*437*t)+.27*np.sin(2*np.pi*3239*t+.3),.65)
test(np.random.default_rng(33).normal(size=F)*.55,.65)
for m in [1,2,4,8,16,32,64]:
    n=F*m
    y=np.clip(2.3*np.sin(2*np.pi*9973*np.arange(n)/n),-1,1)
    a=np.abs(np.fft.rfft(y))[:20001]*2/n
    base=a[9973];a[9973]=0
    print('ideal LP clip',m,round(db(np.linalg.norm(a)/base),2))
for fs in [44100,48000,96000,192000]:
    for i in [1,2,4,8]:
        R=fs*i
        L=161 if R==44100 else (97 if R==48000 else 33)
        h=firwin(L,.5,window=('kaiser',10.5))
        w,H=freqz(h,worN=65536,fs=2*R)
        print(R,L,round(max(db(H[w>=R-20000])),2),round(max(abs(db(H[w<=20000]))),6))
import numpy as np
for m in [2,4,8,16,32]:
    n=48000*m
    v=2.3*np.sin(2*np.pi*9973*np.arange(n)/n)
    u=np.roll(v,1)
    def A(t):return -.5*np.maximum(abs(t)-1,0)**2
    d=(A(v)-A(u))/(v-u)
    y=v+.5*(d+np.roll(d,-1))
    a=np.abs(np.fft.rfft(y))[:20001]*2/n
    base=a[9973];a[9973]=0
    print(m,20*np.log10(np.linalg.norm(a)/base),base)
for f in [50,1000]:
    mix=.04
    F=48000
    y=.5*np.sin(2*np.pi*f*np.arange(F)/F)
    for n in range(1,41):
        y=valve(core(y,F),F,mix)
        if n in (1,10,20,40):
            a=np.abs(np.fft.rfft(y[F//2:]))*4/F
            print('stack',f,n,np.round([db(2*a[f//2]),db(a[f]/a[f//2]),db(a[3*f//2]/a[f//2])],3))
def blind(x):
    y=x.copy()
    i=2; count=0; prev={}
    while i+2<len(x):
        T=abs(x[i]); s=np.sign(x[i])
        eps=max(2e-7,2e-5*T)
        j=i+1
        while j<len(x) and abs(x[j]-x[i])<=eps: j+=1
        n=j-i
        if 3<=n<=288 and T>=.01 and j+1<len(x):
            a,b,c,d=s*x[[i-2,i-1,j,j+1]]/T
            p,q,v,w=b-a,c-d,1-b,1-c
            if min(p,q)>0 and min(v,w)*T>3*eps:
                E=(max(0,v-p)+max(0,w-q))/(p+q+v+w+1e-12)
                def gate(l,h,t):
                    z=np.clip((t-l)/(h-l),0.,1.)
                    return 1-z**3*(10-15*z+6*z*z)
                C=gate(.15,.55,E)*gate(.85*288,289,n)
                if s not in prev or i-prev[s][0]>4800 or abs(T-prev[s][1])>max(4*eps,.0002*T): C*=.65
                prev[s]=(i,T)
                k=np.array([-1,0,n+1,n+2],float)
                y0=np.zeros(n); t=np.arange(1,n+1)
                for h,z in zip(k,[a,b,c,d]):
                    u=k[k!=h]
                    y0+=z*np.prod((t[:,None]-u)/(h-u),axis=1)
                C*=gate(2,3,max(y0))
                if C>=.35:
                    count+=1
                    y[i:j]+=C*(s*T*np.clip(y0,1,2)-x[i:j])
        i=j
    return y,count
t=np.arange(48000)/48000
for f in [50,200,1000,5000]:
    x=np.sin(2*np.pi*f*t+.27)
    u=np.clip(x,-.8,.8)
    y,k=blind(u)
    print(f,k,blind(x)[1],round(db(np.linalg.norm(x-u)/np.linalg.norm(x-y)),3))

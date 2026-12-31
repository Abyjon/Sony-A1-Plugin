"""RT917 sound prep. Python 3 standard library, no camera or card access."""
import argparse,math,random,struct,wave
from pathlib import Path
RATE=24000
MAX=1600*31

def sample():
    # Original shutter effect. Two short damped impacts and a light return spring.
    rng=random.Random(917)
    out=[]
    prev=0
    for i in range(2400):
        n=rng.uniform(-1,1)
        x=0
        for start,amp,decay,freq in [(0.001,1,0.004,1840),(0.005,0.33,0.006,680),
                                      (0.022,0.23,0.003,2910),(0.038,0.72,0.005,1460),
                                      (0.041,0.52,0.009,880),(0.053,0.16,0.007,2350)]:
            t=i/RATE-start
            if t<0:continue
            k=2*math.pi*freq*t
            x+=amp*math.exp(-t/decay)*min(1,8000*t)*(.6*(n-prev*.60)+.5*math.sin(k)+.30*math.sin(k*.33))
        out.append(x);prev=n
    return out

def convert(src,start):
    if not math.isfinite(start) or start<0:raise ValueError('Use a nonnegative offset in seconds')
    with wave.open(str(src),'rb') as r:
        w,c,hz=r.getsampwidth(),r.getnchannels(),r.getframerate()
        if r.getcomptype()!='NONE' or w not in (1,2,3,4) or c not in (1,2) or not 8000<=hz<=192000:
            raise ValueError('Use PCM WAV, mono or stereo, 8-192 kHz')
        r.setpos(round(start*hz))
        buf=r.readframes(math.ceil(MAX*hz/RATE)+40)
    mono=[]
    for p in range(0,len(buf)-w*c+1,w*c):
        mono.append(sum(int.from_bytes(buf[j:j+w],'little',signed=w!=1)-(128 if w==1 else 0)
                        for j in range(p,p+w*c,w))/c)
    # Windowed-sinc conversion with a low-pass cutoff for downsampling.
    scale=min(1,RATE/hz)*.94
    out=[]
    for i in range(min(MAX,int(len(mono)*RATE/hz))):
        at=i*hz/RATE
        acc=weight=0
        for j in range(max(0,int(at)-31),min(len(mono),int(at)+33)):
            d=j-at;y=math.pi*d*scale
            v=(math.sin(y)/y if y else 1)*(.5+.5*math.cos(d*math.pi/32))
            weight+=v;acc+=mono[j]*v
        out.append(acc/weight)
    return out

def write(samples,path):
    if not samples or not max(map(abs,samples)):raise ValueError('Empty or silent audio')
    gain=10240/max(map(abs,samples))
    pcm=[round(gain*x*min(1,i/8,(len(samples)-1-i)/80)) for i,x in enumerate(samples)]
    with wave.open(str(path),'wb') as w:
        w.setparams((1,2,RATE,len(pcm),'NONE',''))
        w.writeframes(struct.pack('<%dh'%len(pcm),*pcm))

if __name__=='__main__':
    parser=argparse.ArgumentParser(description='Prepare an A1CLICK.WAV for RT934. No input generates an original shutter effect.')
    parser.add_argument('input',nargs='?',type=Path)
    parser.add_argument('--start',type=float,default=0)
    parser.add_argument('--out',type=Path,default=Path('A1CLICK.WAV'))
    args=parser.parse_args()
    if args.input and args.input.resolve()==args.out.resolve():parser.error('Choose a different output path')
    samples=convert(args.input,args.start) if args.input else sample()
    write(samples,args.out)
    print(args.out,len(samples),'samples, 24000 Hz mono, signed 16-bit PCM')

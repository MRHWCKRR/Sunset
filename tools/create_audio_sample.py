from pathlib import Path
import math, struct

def create_sample():
    path=Path(__file__).resolve().parents[1]/'sd-card/audio/test-tone.pcm'
    path.parent.mkdir(parents=True,exist_ok=True)
    with path.open('wb') as f:
        for i in range(44100*3):
            t=i/44100
            freq=(440,554,660)[min(2,int(t))]
            env=min(1,(t%1)*30,(1-t%1)*30)
            v=int(5000*env*math.sin(2*math.pi*freq*t))
            f.write(struct.pack('<hh',v,v))
    print(path)

if __name__ == '__main__':
    create_sample()

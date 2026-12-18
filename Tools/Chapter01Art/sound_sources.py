"""収録素材を使わずに、検証用の風・雑踏・足音の原音を作る。"""

from array import array
from math import exp, pi, sin, tau
from pathlib import Path
from random import Random
import sys
import wave

RATE = 24000


def export(path, values, peak):
    size = max(abs(value) for value in values)
    with wave.open(str(path),'wb') as stream:
        stream.setparams((1,2,RATE,0,'NONE','not compressed'))
        stream.writeframes(array('h',(round(32767*peak*value/size) for value in values)).tobytes())


def wind(seconds, random):
    low = high = 0.
    for i in range(seconds*RATE):
        t = i/RATE
        noise = random.uniform(-1,1)
        low += .018*(noise-low)
        high += .21*(noise-high)
        gust = .57+.22*sin(tau*t/seconds*3)+.16*sin(tau*t/seconds*7+.8)
        yield gust*(low*.85+(high-low)*.23)


def step(seconds, random):
    low = grain = 0.
    for i in range(round(seconds*RATE)):
        t = i/RATE
        noise = random.uniform(-1,1)
        low += .041*(noise-low)
        grain += .34*(noise-grain)
        heel = min(1,t*220)*exp(-t*39)
        toe = min(1,max(0,t-.045)*165)*exp(-max(0,t-.045)*26)
        yield heel*(low+sin(tau*89*t)*.39) + toe*(grain-low)*.6


def chatter(seconds, random):
    total = seconds*RATE
    mix = [0.]*total
    for _ in range(8):
        pitch = random.uniform(102,225)
        pan = random.randrange(total)
        while pan<total*2:
            duration = random.uniform(.14,.42)
            vowel = random.choice(((420,1350),(620,1180),(330,1800),(500,1550)))
            harmonics = [(h,exp(-((h*pitch-vowel[0])/145)**2)*.62+
                           exp(-((h*pitch-vowel[1])/235)**2)*.22)
                         for h in range(1,13)]
            gain = random.uniform(.26,.82)
            wobble = random.uniform(.4,1.4)
            for n in range(int(RATE*duration)):
                t = n/RATE
                envelope = sin(pi*t/duration)**1.6
                phase = tau*pitch*t+wobble*sin(11*t)
                voice = sum(a*sin(h*phase) for h,a in harmonics)
                mix[(pan+n)%total] += gain*envelope*(voice*.6+random.uniform(-.15,.15))
            pan += int(RATE*(duration+random.uniform(.09,.53)))
    return mix


if __name__=='__main__':
    destination=Path(sys.argv[1]).resolve()
    if 'Scratch' not in destination.parts:
        raise ValueError('原音の書き出し先は Work/Scratch')
    destination.mkdir(parents=True,exist_ok=True)
    for name,seconds,generate,seed,peak in (
            ('SW_Chapter01Wind',14,wind,3842,.52),
            ('SW_Chapter01Market',18,chatter,7751,.61),
            ('SW_Chapter01StepL',.23,step,1981,.71),
            ('SW_Chapter01StepR',.25,step,2303,.69)):
        material=list(generate(seconds,Random(seed)))
        if generate is wind:
            join=RATE//10
            material=material[join:-join]+[
                material[-join+i]*(1-i/join)+material[i]*(i/join) for i in range(join)]
        export(destination/(name+'.wav'),material,peak)

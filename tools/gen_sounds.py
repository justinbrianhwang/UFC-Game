"""Synthesises every sound effect used by the game into assets/sounds/*.wav.

Pure standard library (wave/math/random) so the audio is 100 % original and license-free.
Run:  python tools/gen_sounds.py
"""
import math
import os
import random
import struct
import wave

SR = 44100
OUT = os.path.join(os.path.dirname(__file__), "..", "assets", "sounds")
random.seed(42)


def write(name, samples, stereo=False):
    os.makedirs(OUT, exist_ok=True)
    path = os.path.join(OUT, name + ".wav")
    peak = max(1e-9, max(abs(s) for s in samples))
    gain = 0.92 / peak
    with wave.open(path, "wb") as w:
        w.setnchannels(1)
        w.setsampwidth(2)
        w.setframerate(SR)
        w.writeframes(b"".join(struct.pack("<h", int(max(-1, min(1, s * gain)) * 32767)) for s in samples))
    print("wrote", path, f"{len(samples) / SR:.2f}s")


def env(t, a, d):
    """attack/decay envelope"""
    if t < a:
        return t / a
    return math.exp(-(t - a) / d)


class LowPass:
    def __init__(self, cutoff):
        self.set(cutoff)
        self.y = 0.0

    def set(self, cutoff):
        rc = 1.0 / (2 * math.pi * cutoff)
        self.a = (1.0 / SR) / (rc + 1.0 / SR)

    def __call__(self, x):
        self.y += self.a * (x - self.y)
        return self.y


def noise():
    return random.uniform(-1, 1)


def impact(dur, body_freq, crack, low_cut, decay):
    lp = LowPass(low_cut)
    out = []
    for i in range(int(dur * SR)):
        t = i / SR
        f = body_freq * (1 + 2.5 * math.exp(-t * 40))           # pitch drop = weight
        body = math.sin(2 * math.pi * f * t) * env(t, 0.002, decay)
        slap = lp(noise()) * env(t, 0.001, decay * 0.6) * 1.6
        snap = noise() * env(t, 0.0005, 0.006) * crack
        out.append(body * 0.9 + slap + snap)
    return out


def whoosh(dur=0.28):
    out = []
    lp = LowPass(800)
    for i in range(int(dur * SR)):
        t = i / SR
        lp.set(400 + 3200 * math.sin(math.pi * t / dur))
        out.append(lp(noise()) * math.sin(math.pi * t / dur) ** 2)
    return out


def bell(dur=2.2):
    partials = [(1.0, 1.0), (2.76, 0.6), (5.4, 0.35), (8.93, 0.2)]
    base = 820
    out = []
    for i in range(int(dur * SR)):
        t = i / SR
        s = sum(a * math.sin(2 * math.pi * base * r * t) * math.exp(-t * (1.4 + r * 0.5)) for r, a in partials)
        s += noise() * math.exp(-t * 60) * 0.4
        # three rapid strikes like a cage-side bell
        for k in (0.33, 0.66):
            if t > k:
                tt = t - k
                s += 0.8 * sum(a * math.sin(2 * math.pi * base * r * tt) * math.exp(-tt * (1.4 + r * 0.5))
                               for r, a in partials)
        out.append(s)
    return out


def crowd(dur, excitement):
    """Layered band-passed noise + random cheers; excitement 0..1."""
    lp1, lp2, lp3 = LowPass(500), LowPass(1500), LowPass(250)
    out = []
    swell_rate = 0.25 + excitement * 0.6
    for i in range(int(dur * SR)):
        t = i / SR
        murmur = lp1(noise()) - lp3(noise()) * 0.6
        roar = lp2(noise()) * (0.25 + 0.75 * excitement)
        swell = 0.75 + 0.25 * math.sin(2 * math.pi * swell_rate * t) * math.sin(2 * math.pi * 0.11 * t)
        out.append((murmur * 1.6 + roar) * swell)
    # loop-friendly crossfade of the last 0.5 s into the start
    n = int(0.5 * SR)
    for i in range(n):
        k = i / n
        out[i] = out[i] * k + out[-n + i] * (1 - k)
    return out[:-n]


def cheer(dur=2.4):
    base = crowd(dur + 0.5, 1.0)
    return [s * env(i / SR, 0.25, 0.9) for i, s in enumerate(base)]


def tone(freq, dur, decay, kind="sine"):
    out = []
    for i in range(int(dur * SR)):
        t = i / SR
        ph = 2 * math.pi * freq * t
        s = math.sin(ph) if kind == "sine" else (1 if math.sin(ph) > 0 else -1) * 0.4
        out.append(s * env(t, 0.002, decay))
    return out


def mix(*tracks):
    n = max(len(t) for t in tracks)
    return [sum(t[i] if i < len(t) else 0 for t in tracks) for i in range(n)]


def menu_music(bars=8, bpm=96):
    """Dark, driving loop: kick, clap, hats, sub bass and a minor-key synth stab."""
    beat = 60 / bpm
    total = int(bars * 4 * beat * SR)
    out = [0.0] * total
    lp = LowPass(900)

    def add(at, samples, vol):
        start = int(at * SR)
        for i, s in enumerate(samples):
            if start + i < total:
                out[start + i] += s * vol

    kick = [math.sin(2 * math.pi * (50 + 120 * math.exp(-i / SR * 30)) * i / SR) * env(i / SR, 0.001, 0.18)
            for i in range(int(0.35 * SR))]
    clap = [lp(noise()) * env(i / SR, 0.001, 0.08) for i in range(int(0.25 * SR))]
    hat = [noise() * env(i / SR, 0.0005, 0.02) for i in range(int(0.06 * SR))]
    roots = [55.0, 55.0, 43.65, 49.0]   # A, A, F, G (A minor feel)
    for bar in range(bars):
        root = roots[bar % 4]
        for b in range(4):
            t0 = (bar * 4 + b) * beat
            add(t0, kick, 0.9)
            if b in (1, 3):
                add(t0, clap, 0.45)
            for h in range(2):
                add(t0 + h * beat / 2 + beat / 4, hat, 0.12)
            bass = [math.sin(2 * math.pi * root * i / SR) * env(i / SR, 0.005, 0.25)
                    for i in range(int(beat * 0.95 * SR))]
            add(t0, bass, 0.55)
        # stab chord on beat 1 of each bar
        chord = [root * 4, root * 4 * 1.189, root * 4 * 1.498]
        stab = [sum(math.sin(2 * math.pi * f * i / SR + math.sin(2 * math.pi * f * 0.5 * i / SR))
                    for f in chord) / 3 * env(i / SR, 0.004, 0.35) for i in range(int(beat * 1.5 * SR))]
        add(bar * 4 * beat, stab, 0.22)
    return out


def main():
    write("punch", impact(0.22, 110, 0.7, 1800, 0.05))
    write("punch_heavy", mix(impact(0.45, 70, 1.0, 1200, 0.09), [s * 0.5 for s in impact(0.45, 45, 0.2, 400, 0.15)]))
    write("kick", impact(0.32, 85, 0.9, 2400, 0.07))
    write("block", mix(impact(0.2, 180, 0.3, 900, 0.03), tone(240, 0.2, 0.04)))
    write("whoosh", whoosh())
    write("bell", bell())
    ko = mix(impact(0.9, 45, 1.0, 700, 0.25), [s * 0.6 for s in cheer(2.6)])
    write("knockout", ko)
    write("crowd_cheer", cheer())
    write("crowd", crowd(12.5, 0.35))
    write("ui_move", tone(880, 0.08, 0.025))
    write("ui_select", mix(tone(660, 0.18, 0.05), [s * 0.7 for s in tone(990, 0.18, 0.08)]))
    write("special", mix(whoosh(0.5), tone(220, 0.5, 0.2, "square")))
    write("menu_music", menu_music())


if __name__ == "__main__":
    main()

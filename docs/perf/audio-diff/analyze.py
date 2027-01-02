#!/usr/bin/env python3
"""The output difference of each change: levels, loudness, bands, time, clicks, stereo, audibility;
10 s clips and one figure per change. Repo root; after kernels.py, render.py, strip.py, loads.py.
Writes agent-out/ad/output.tsv and agent-out/audio-diff/."""
import math, os, sys, wave
import numpy as np
from scipy.signal import lfilter
os.environ.setdefault('MATPLOTLIBRC', os.path.abspath('agent-out/ad/matplotlibrc'))
open(os.environ['MATPLOTLIBRC'], 'a').close()
import matplotlib; matplotlib.use('Agg')
import matplotlib.pyplot as plt
sys.path.insert(0, 'tools/demo')
import meter
import render as r

W, OUT = r.W, f'{r.R}/agent-out/audio-diff'
SPL_AT_FULL_SCALE = 100.0            # assumed playback level: a full-scale sine is 100 dB SPL
MASK_OFFSET = 20.0                   # assumed: a difference 20 dB under the music of its band is masked
CENTRES = 1000 * 2 ** (np.arange(-16, 14) / 3)        # 25 Hz .. 20 kHz
Q16_RMS_DB = 20 * math.log10(2 ** -15 / math.sqrt(12))

def db(x): return 20 * math.log10(x) if x > 0 else -math.inf

def threshold_spl(f):                # Terhardt's fit of the threshold in quiet (from memory: assumed)
    k = f / 1000
    return 3.64 * k ** -0.8 - 6.5 * np.exp(-0.6 * (k - 3.3) ** 2) + 1e-3 * k ** 4

def band_powers(x, rate, n=8192):
    """[frame][band] mean-square of a mono signal; a full-scale sine reads -3 dB."""
    w = np.hanning(n); f = np.fft.rfftfreq(n, 1 / rate)
    edges = [(np.searchsorted(f, c / 2 ** (1 / 6)), np.searchsorted(f, c * 2 ** (1 / 6))) for c in CENTRES]
    frames = max((len(x) - n) // (n // 2) + 1, 1)
    out = np.zeros((frames, len(CENTRES)))
    for i in range(frames):
        s = x[i * n // 2:i * n // 2 + n]
        p = np.abs(np.fft.rfft(s * w[:len(s)], n)) ** 2 * 2 / (n * (w ** 2).sum())
        c = np.concatenate(([0], np.cumsum(p)))
        out[i] = [c[b] - c[a] for a, b in edges]
    return out

def loudness(x, rate):
    ch = []
    for c in x.T:
        for b0, b1, b2, a1, a2 in meter.k_weighting(rate):
            c = lfilter([b0, b1, b2], [1, a1, a2], c)
        ch.append(c)
    step = rate // 10
    tenths = sum(np.add.reduceat(c[:len(c) // step * step] ** 2, np.arange(0, len(c) // step * step, step)) for c in ch)
    return meter.integrated([float(tenths[i:i + 4].sum()) / (4 * step) for i in range(len(tenths) - 3)])

def load(path, ch):
    return np.asarray(r.floats(path), dtype=np.float64).reshape(-1, ch)

def measure(a, b, rate):
    d = b - a
    peak, rms = float(np.abs(d).max()), float(np.sqrt((d ** 2).mean()))
    music = float(np.sqrt((a ** 2).mean()))
    M = band_powers(a.mean(1), rate)
    # Each ear on its own, the louder difference: a mono sum would hide a difference of opposite signs.
    D = np.maximum.reduce([band_powers(d[:, c], rate) for c in range(d.shape[1])])
    # a band's level as dB SPL of the sine with the same power
    spl = lambda p: 10 * np.log10(p * 2 + 1e-30) + SPL_AT_FULL_SCALE
    over_thr = spl(D) - threshold_spl(CENTRES)
    ratio = 10 * np.log10((D + 1e-30) / (M + 1e-30))
    heard = (over_thr > 0) & (ratio > -MASK_OFFSET)
    total = 10 * np.log10((D.sum(0) + 1e-30) / (M.sum(0) + 1e-30))
    used = M.sum(0) > M.sum(0).max() * 1e-6
    worst = int(np.where(used, total, -999).argmax())
    sec = [float(np.abs(d[i:i + rate]).max()) for i in range(0, len(d), rate)]
    step = lambda x: float(np.abs(np.diff(x, axis=0)).max())
    return dict(
        n=len(a), seconds=len(a) / rate, peak=db(peak), rms=db(rms), music=db(music),
        dlufs=loudness(b, rate) - loudness(a, rate),
        band_hz=float(CENTRES[worst]), band_db=float(total[worst]),
        over_thr=float(over_thr.max()), heard=int(heard.sum()), cells=int(heard.size),
        t_peak=float(np.abs(d).max(1).argmax() / rate),
        secs=sum(s > 0 for s in sec), secs_n=len(sec),
        click=db(step(d)), click_music=db(step(a)),
        left=db(float(np.sqrt((d[:, 0] ** 2).mean()))), right=db(float(np.sqrt((d[:, -1] ** 2).mean()))),
        diff16=int((np.round(np.clip(a, -1, 1) * 32767) != np.round(np.clip(b, -1, 1) * 32767)).sum()))

def final(cfg, v, mat): return r.render(cfg, v, mat) + '/final.f32'
def kern(kernel, v, cxx, flags, arg=''):
    return f'{W}/k/{kernel}-{v}-{cxx}-{flags.replace(" ", "_")}{"." + arg if arg else ""}.f32'

def cases(p):
    """(label, before, after, rate, channels)"""
    c = lambda label, cfg, mat, rate=44100: (label, final(cfg, 'base', mat), final(cfg, p, mat), rate, 2)
    load_ = lambda label, cfg, m: (label, f'{W}/l/{cfg}-base/load_{m}.f32', f'{W}/l/{cfg}-{p}/load_{m}.f32', 48000, 2)
    if p == 'p95':
        return [c('demo, phone flags', 'arm', 'demo'), load_('standard load, phone flags', 'arm', 'standard'),
                c('POLY pad alone, phone flags', 'arm', 'solo_pump_pad'),
                ('chorus alone, 3 modes x 3 inputs, phone flags', kern('chorus', 'base', 'clang++', 'fma fast'),
                 kern('chorus', p, 'clang++', 'fma fast'), 48000, 2)]
    if p == 'p107':
        return [c('demo, phone flags', 'arm', 'demo'), c('strings alone, phone flags', 'arm', 'solo_sf'),
                c('8 SoundFont tracks, phone flags', 'arm', 'sfsong'),
                c('8 tracks + demo bell EQ, phone flags', 'arm', 'sf_bell59'),
                c('8 tracks + 3 bells 20 Hz +12 dB, phone flags', 'arm', 'sf_3bells20'),
                ('module, all presets x 6 keys, clang fast', kern('sf', 'base', 'clang++', 'fast', 'Factory.sf2'),
                 kern('sf', p, 'clang++', 'fast', 'Factory.sf2'), 44100, 2)]
    return [c('demo, desktop', 'gcc', 'demo'), c('demo, phone flags', 'arm', 'demo'),
            c('MONO bass alone, desktop', 'gcc', 'solo_mono'),
            ('voice, 5 presets x 10 s', kern('mono', 'base', 'g++', 'x86', 'presets'), kern('mono', p, 'g++', 'x86', 'presets'), 48000, 1),
            ('voice, 400 random settings x 2 s', kern('mono', 'base', 'g++', 'x86', 'random'), kern('mono', p, 'g++', 'x86', 'random'), 48000, 1),
            c('MONO + 3 bells 20 Hz +12 dB', 'gcc', 'strip_3_bells_20_Hz__12_dB_high_Q'),
            c('MONO + CRUSH 0F', 'gcc', 'strip_no_EQ__CRUSH_0F')]

def write_wav(path, x, rate):
    with wave.open(path, 'wb') as w:
        w.setnchannels(x.shape[1]); w.setsampwidth(2); w.setframerate(rate)
        w.writeframes(np.round(np.clip(x, -1, 1) * 32767).astype('<i2').tobytes())

def clips(name, a, b, rate, seconds=10):
    d = b - a
    n = min(int(seconds * rate), len(d))
    e = np.concatenate(([0], np.cumsum((d ** 2).sum(1))))
    starts = np.arange(0, len(d) - n + 1, rate)
    s = int(starts[np.argmax(e[starts + n] - e[starts])])
    a, b, d = a[s:s + n], b[s:s + n], d[s:s + n]
    gain = math.floor(db(0.9 / np.abs(d).max()))
    write_wav(f'{OUT}/{name}-before.wav', a, rate)
    write_wav(f'{OUT}/{name}-after.wav', b, rate)
    write_wav(f'{OUT}/{name}-diff_gain{gain:+d}dB.wav', d * 10 ** (gain / 20), rate)
    return a, d, s / rate, gain

def figure(name, title, a, d, rate, start, gain):
    BLUE, ORANGE, INK = '#2a78d6', '#eb6834', '#52514e'
    m, x = a.mean(1), d[:, 0]
    fig, ax = plt.subplots(4, 1, figsize=(11, 12), constrained_layout=True)
    t = start + np.arange(len(m)) / rate
    step = max(len(m) // 4000, 1)
    for axis, y, colour, label in ((ax[0], m, BLUE, 'before (mono sum)'), (ax[1], x, ORANGE, 'after - before (left)')):
        n = len(y) // step * step
        axis.fill_between(t[:n:step], y[:n].reshape(-1, step).min(1), y[:n].reshape(-1, step).max(1), color=colour, lw=0.4)
        axis.set_title(label, loc='left', color=INK); axis.set_xlabel('time in the render (s)'); axis.set_ylabel('full scale')
    for y, colour, label in ((m, BLUE, 'music'), (x, ORANGE, 'difference')):
        p = 10 * np.log10(band_powers(y, rate).mean(0) * 2 + 1e-30)
        ax[2].semilogx(CENTRES, p, color=colour, lw=2, label=label)
    ax[2].semilogx(CENTRES, threshold_spl(CENTRES) - SPL_AT_FULL_SCALE, color=INK, lw=1, ls='--',
                   label=f'threshold in quiet, full scale = {SPL_AT_FULL_SCALE:.0f} dB SPL (assumed)')
    ax[2].set_ylim(-220, 5); ax[2].set_xlabel('third-octave band (Hz)'); ax[2].set_ylabel('mean level (dBFS)')
    ax[2].legend(frameon=False); ax[2].set_title('spectrum', loc='left', color=INK)
    im = ax[3].specgram(x + 1e-30, NFFT=2048, Fs=rate, noverlap=1024, cmap='Blues', vmin=-220, vmax=-80,
                        xextent=(start, start + len(x) / rate))[3]
    ax[3].set_title('spectrogram of the difference', loc='left', color=INK)
    ax[3].set_xlabel('time in the render (s)'); ax[3].set_ylabel('Hz')
    fig.colorbar(im, ax=ax[3], label='dB/Hz re full scale')
    fig.suptitle(f'{title}. Diff clip gain {gain:+d} dB.')
    fig.savefig(f'{OUT}/{name}.png', dpi=100); plt.close(fig)

CLIP = {'p95': 'standard load, phone flags', 'p97': 'demo, desktop', 'p101': 'demo, desktop', 'p107': 'demo, phone flags'}
NAME = {'p95': '95-chorus', 'p97': '97-decimator', 'p101': '101-tangent', 'p107': '107-soundfont'}

def main():
    os.makedirs(OUT, exist_ok=True)
    rows = []
    for p, clip in CLIP.items():
        for label, before, after, rate, ch in cases(p):
            a, b = load(before, ch), load(after, ch)
            m = measure(a, b, rate)
            rows.append(dict(patch=p, case=label, **m))
            print(p, label, {k: (round(v, 2) if isinstance(v, float) else v) for k, v in m.items()}, flush=True)
            if label == clip:
                ca, cd, start, gain = clips(NAME[p], a, b, rate)
                figure(NAME[p], f'#{p[1:]}, {label}', ca, cd, rate, start, gain)
            del a, b
    # #101's worst random setting, with the unchanged voice moved one float step beside it.
    get = lambda v: load(kern('mono', v, 'g++', 'x86', 'random'), 1).reshape(400, -1)
    a, b = get('base'), get('p101')
    i = int(np.abs(b - a).max(1).argmax())
    for v, y in (('101-worst-setting', b[i]), ('101-one-float-step', get('ulp')[i])):
        clips(v, a[i][:, None], y[:, None], 48000, 2)
    print('worst random setting', i)
    with open(f'{W}/output.tsv', 'w') as f:
        f.write('\t'.join(rows[0]) + '\n')
        for x in rows: f.write('\t'.join(map(str, x.values())) + '\n')

if __name__ == '__main__':
    main()

#!/usr/bin/env python3
"""pt-bench's loads (standard, heavy and every part, MONO x8 among them) and a SoundFont song of 8 tracks:
after against before. Repo root; after engine.sh. Writes agent-out/ad/loads.tsv."""
import copy, glob, json, os, subprocess
from concurrent.futures import ThreadPoolExecutor
import render as r

def sf_song():
    """The demo's STRINGS on 8 tracks, each a preset and a four-note chord that changes every beat."""
    p = json.load(open(f'{r.R}/shell/web/demo.ptp'))
    strings = next(i for i in p['instruments'] if i.get('id') == 9)
    presets = [48, 0, 4, 16, 33, 61, 73, 89]
    p['instruments'] = [dict(strings, id=t, preset=0, sfPreset=presets[t], name=f'SF{t}') for t in range(8)]
    p['fxSlots'] = [{}, {}]
    empty = [{} for _ in range(16)]
    p['phrases'] = []
    for t in range(8):
        steps = copy.deepcopy(empty)
        for s in range(0, 16, 4):
            n = 24 + t * 5 + s
            steps[s] = {'note': {'pitch': n % 12, 'octave': n // 12}, 'volume': 100, 'instrument': t}
        p['phrases'].append({'id': t, 'steps': steps})
    chain = lambda t: {'id': t, 'phraseRefs': [t] * 8 + [-1] * 8, 'transposeValues': [0] * 16}
    p['chains'] = [chain(t) for t in range(8)]
    p['tracks'] = [{'id': t, 'chainRefs': [t] * 2} for t in range(8)]
    p['tables'] = []
    json.dump(p, open(f'{r.W}/mat/sfsong.ptp', 'w'))
    # The same with an EQ on every track: the demo's MONO BASS bell, and three +12 dB bells at 20 Hz.
    for name, bands in (('sf_bell59', [{'type': 3, 'freq': 59, 'gain': 160}]),
                        ('sf_3bells20', [{'type': 3, 'freq': 1, 'gain': 240, 'q': 255}] * 3)):
        q = copy.deepcopy(p)
        q['eqPresets'][1]['bands'] = (bands + [{}, {}])[:3]
        for i in q['instruments']: i['eqSlot'] = 1
        json.dump(q, open(f'{r.W}/mat/{name}.ptp', 'w'))

def bench(cfg, v):
    d = f'{r.W}/l/{cfg}-{v}'
    if not os.path.exists(f'{d}/done'):
        os.makedirs(d, exist_ok=True)
        subprocess.run([f'{r.W}/bin/bench-{cfg}-{v}', '--load', 'all', '--runs', '1', '--seconds', '10'],
                       env=dict(os.environ, AD_TAPS=d), cwd=d, check=True, stdout=subprocess.DEVNULL)
        open(f'{d}/done', 'w').close()
    return d

def main():
    sf_song()
    with ThreadPoolExecutor(3) as ex:
        list(ex.map(lambda j: bench(*j), [(c, v) for c in r.CFGS for v in ['base', *r.PATCHES]]))
        list(ex.map(lambda j: r.render(*j), [(c, v, 'sfsong') for c in r.CFGS for v in ['base', 'p107', 'p95']] +
                    [('arm', v, m) for v in ['base', 'p107'] for m in ['sf_bell59', 'sf_3bells20']]))
    with open(f'{r.W}/loads.tsv', 'w') as f:
        f.write('patch\tcfg\tmaterial\tsamples\tdiffer\tfirst\tfirst_size\tmax\trms\tpeak\n')
        for c in r.CFGS:
            for p in r.PATCHES:
                pairs = [(os.path.basename(x)[5:-4], x, f'{r.W}/l/{c}-{p}/{os.path.basename(x)}')
                         for x in sorted(glob.glob(f'{r.W}/l/{c}-base/load_*.f32'))
                         if os.path.exists(f'{r.W}/l/{c}-{p}/{os.path.basename(x)}')]   # MVERB's program depends on timing
                if p in ('p95', 'p107'):
                    pairs.append(('sfsong', f'{r.W}/r/{c}-base-sfsong/final.f32', f'{r.W}/r/{c}-{p}-sfsong/final.f32'))
                for m, a, b in pairs:
                    row = (p, c, m, *r.compare(r.floats(a), r.floats(b)))
                    f.write('\t'.join(map(str, row)) + '\n')
                    if row[4]: print(p, c, '%-22s differ %8d/%8d first %d max %.2e rms %.2e' % (m, row[4], row[3], row[5], row[7], row[8]))

if __name__ == '__main__':
    main()

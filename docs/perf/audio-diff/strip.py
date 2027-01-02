#!/usr/bin/env python3
"""#97 / #101: how the MONO strip's settings scale a difference of the voice. The demo's MONO part alone,
one strip setting changed at a time. Repo root; after render.py. Writes agent-out/ad/strip.tsv."""
import copy, json, os
import render as r

M = f'{r.W}/mat'
solo = json.load(open(f'{M}/solo_mono.ptp'))

def variant(name, eq=None, ins=None, top=None):
    p = copy.deepcopy(solo)
    mono = next(i for i in p['instruments'] if i.get('id') == 1)
    if eq is not None:
        if eq: p['eqPresets'][1]['bands'] = (eq + [{}, {}])[:3]
        else: mono.pop('eqSlot', None)
    mono.update(ins or {}); p.update(top or {})
    json.dump(p, open(f'{M}/strip_{name}.ptp', 'w'))
    return f'strip_{name}'

VARIANTS = [
    ('as in the demo', {}),
    ('no EQ', {'eq': []}),
    ('low cut only', {'eq': [{'type': 2, 'freq': 30}]}),
    ('bell only', {'eq': [{'type': 3, 'freq': 59, 'gain': 160}]}),
    ('low cut 20 Hz', {'eq': [{'type': 2, 'freq': 1, 'q': 128}]}),
    ('bell 20 Hz +12 dB high Q', {'eq': [{'type': 3, 'freq': 1, 'gain': 240, 'q': 255}]}),
    ('3 bells 20 Hz +12 dB high Q', {'eq': [{'type': 3, 'freq': 1, 'gain': 240, 'q': 255}] * 3}),
    ('3 bells 40 Hz +12 dB high Q', {'eq': [{'type': 3, 'freq': 26, 'gain': 240, 'q': 255}] * 3}),
    ('no EQ, DRIVE FF', {'eq': [], 'ins': {'drive': 255}}),
    ('no EQ, CRUSH 0F', {'eq': [], 'ins': {'crush': 15}}),
    ('no EQ, filter LP cut 10 res E0', {'eq': [], 'ins': {'filterType': 'LP', 'filterCut': 16, 'filterRes': 224}}),
]

def main():
    rows = []
    for label, kw in VARIANTS:
        name = variant(''.join(c if c.isalnum() else '_' for c in label), **kw)
        for patch in ('p97', 'p101'):
            res = []
            for tap in ('mono1_voice', 'final'):
                a = r.floats(r.render('gcc', 'base', name, tap) + f'/{tap}.f32')
                b = r.floats(r.render('gcc', patch, name, tap) + f'/{tap}.f32')
                res.append(r.compare(a, b))
            rows.append((patch, label, res[0][4], res[1][4], res[1][6], res[1][4] / max(res[0][4], 1e-30)))
            print('%s %-32s voice %.2e final %.2e peak %.3f gain %.0f' % rows[-1], flush=True)
    # CRUSH: how often a difference of the voice crosses a step of the crusher.
    for crush in (4, 8, 12, 15):
        name = variant(f'crush{crush}', eq=[], ins={'crush': crush})
        for patch in ('p97', 'p101'):
            a = r.floats(r.render('gcc', 'base', name) + '/final.f32').astype(float)
            d = abs(r.floats(r.render('gcc', patch, name) + '/final.f32') - a)
            print(f'crush {crush:2d} {patch}: max {d.max():.2e}, samples over 1e-4: {(d > 1e-4).sum()} of {len(d)}')
    with open(f'{r.W}/strip.tsv', 'w') as f:
        f.write('patch\tstrip\tvoice_max\tfinal_max\tfinal_peak\tgain\n')
        for x in rows: f.write('\t'.join(map(str, x)) + '\n')

if __name__ == '__main__':
    main()

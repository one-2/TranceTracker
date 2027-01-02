#!/usr/bin/env python3
"""The projects rendered: the demo song, the two fixtures, and the demo with one part alone.
Run from the repo root. Writes agent-out/ad/mat/*.ptp."""
import copy, json, os, shutil

R = os.getcwd(); M = f'{R}/agent-out/ad/mat'
os.makedirs(M, exist_ok=True)
demo = json.load(open(f'{R}/shell/web/demo.ptp'))
for n, p in (('demo', 'shell/web/demo.ptp'), ('v2_basic', 'tools/tests/fixtures/v2_basic.ptp'),
             ('v2_dragonfly', 'tools/tests/fixtures/v2_dragonfly.ptp')):
    shutil.copy(f'{R}/{p}', f'{M}/{n}.ptp')

ins = {i['id']: i for i in demo['instruments']}
chorus = [i for i, x in ins.items() if 2 < len(x.get('fxSends', [])) + 2 and any(x.get('fxSends', []))]
print('instruments with an extra-bus send:', {i: (ins[i].get('name'), ins[i].get('fxSends')) for i in chorus})

def only(ids, name):
    """The demo with the notes of every other instrument removed."""
    p = copy.deepcopy(demo)
    kept = 0
    for ph in p['phrases']:
        for st in ph['steps']:
            if st.get('instrument') in ids: kept += 1
            elif 'note' in st: st.pop('note')
    assert kept, name
    json.dump(p, open(f'{M}/{name}.ptp', 'w'))

only({1}, 'solo_mono')
only({9}, 'solo_sf')
only({2}, 'solo_pump_pad')

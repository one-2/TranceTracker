#!/usr/bin/env python3
"""Add the stage taps to a copy of native/. The same calls go into the before and the after build."""
import sys

root = sys.argv[1]
def edit(path, anchor, text, before=False, count=1):
    p = f'{root}/{path}'
    s = open(p).read()
    assert s.count(anchor) >= 1, (path, anchor)
    if '#include "ad_tap.h"' not in s:
        s = '#include "ad_tap.h"\n' + s
    s = s.replace(anchor, text + anchor if before else anchor + text, count)
    open(p, 'w').write(s)

E_, M, Z = 'engine-mix.cpp', 'synths/va/mono/engine.cpp', 'synths/va/mono/mz101/Engine.cpp'
# MONO: inside Mz101, then the tracker's voice around it.
edit(Z, '    // A trace of thermal noise at the input', '    ad_tap1("mz1_g", g);\n', before=True)
edit(Z, '    return softClip(filtered * amp);', '    ad_tap1("mz2_vcf", filtered);\n    ad_tap1("mz3_tick", softClip(filtered * amp));\n', before=True)
edit(Z, 'const float y = decimator.output();', '\n        ad_tap1("mz4_decim", y);')
edit(Z, 'out[i] = hp * volume;', '\n        ad_tap1("mz5_dcblock", out[i]);')
edit(M, 'quiet_ = resting ? quiet_ + frames : 0;', 'ad_tap("mono1_voice", out, frames);\n        ', before=True)
edit(M, 'if (quiet_ >= quietSamples_) asleep_ = true;', '\n        ad_tap1("mono2_asleep", asleep_ ? 1.0f : 0.0f);\n        ad_tap1("mono2_peak", peak);')
# SoundFont
edit(E_, 'tsf_render_float_channel(h, t, buf + from * 2, next - from, 0 /* overwrite */);',
     '\n        ad_tap("sf1_tsf", buf + from * 2, (size_t)(next - from) * 2);')
edit(E_, 'runChain(sv.chain, sfBuf, from, to);', '\n        ad_tap("sf2_chain", sfBuf + from * 2, (size_t)(to - from) * 2);')
# The mix. dry = every voice after its strip; the bus and return stages follow.
edit(E_, '    processBuses(b);\n', '    ad_tap("m1_dry", output, numFrames * 2);\n    ad_tap("m1_revsend", revSendBufL, numFrames);\n    ad_tap("m1_dlysend", dlySendBufL, numFrames);\n', before=True)
edit(E_, '    mixFxReturns(b);\n', '    ad_tap("m2_revwet", revWetL, numFrames);\n    ad_tap("m2_dlywet", dlyWetL, numFrames);\n', before=True)
edit(E_, '    // Master EQ → bus FX → limiter;', '    ad_tap("m3_premaster", output, numFrames * 2);\n', before=True)
H = 'effects/master-chain.h'
edit(H, '        for (int at = 0; at < numFrames; at += CHUNK) {', '        ad_tap("m4_eq", buf, numFrames * channelCount);\n', before=True)
edit(H, '        if (limit) limiter.process(buf, numFrames, channelCount);', '        ad_tap("m5_ott_dust", buf, numFrames * channelCount);\n', before=True)
B = 'effects/fx-bus.h'
edit(B, 'else            fx->process(inL, inR, wetL, wetR, numFrames);',
     '\n        const std::string ad = "bus" + std::to_string(type);\n        ad_tap(ad + "_in", inL, numFrames);\n        ad_tap(ad + "_out", wetL, numFrames);')
# The export's float samples, before they become 16 bits.
edit('songcore/wav_writer.h', 'void append_interleaved(', '', before=True)
s = open(f'{root}/songcore/wav_writer.h').read()
i = s.index('void append_interleaved('); j = s.index('{', i) + 1
sig = s[i:j]
args = [a.split()[-1].lstrip('*&') for a in sig[sig.index('(') + 1:sig.index(')')].split(',')]
s = s[:j] + f'\n        ad_tap("final", {args[0]}, static_cast<size_t>({args[1]}) * 2);' + s[j:]
open(f'{root}/songcore/wav_writer.h', 'w').write(s)
# pt-bench: the float blocks of each load (ad_bench).
edit('../tools/bench/bench.cpp', 'engine->processLiveBlock(out, FRAMES, 2, static_cast<float>(RATE));\n            const auto b = std::chrono::steady_clock::now();',
     '\n            ad_tap("load_" + spec.name, out, FRAMES * 2);')
